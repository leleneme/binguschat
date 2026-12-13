// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "message_text.hpp"
#include "emoji.hpp"
#include "emoji_image.hpp"
#include "style.hpp"

#include <QFontMetricsF>
#include <QPainter>
#include <QTextBoundaryFinder>
#include <QTextLayout>

#include <algorithm>
#include <array>
#include <cmath>

namespace binguschat::ui {

namespace {

    // Opaque in both themes, so text drawn in it disappears.
    QColor spoiler_cover(const QPalette& palette)
    {
        QColor base = palette.color(QPalette::Base);
        QColor text = palette.color(QPalette::Text);

        return QColor::fromRgbF(base.redF() * 0.7f + text.redF() * 0.3f, base.greenF() * 0.7f + text.greenF() * 0.3f,
            base.blueF() * 0.7f + text.blueF() * 0.3f);
    }

    using markdown::Block;
    using markdown::Run;

    const QChar NBSP = QChar::Nbsp;

    constexpr int QUOTE_INDENT = 14;
    constexpr int QUOTE_BAR = 3;
    constexpr int LIST_STEP = 18;
    constexpr int CODE_PAD_X = 8;
    constexpr int CODE_PAD_Y = 6;
    constexpr int CODE_GAP = 3;
    constexpr int HEADING_GAP = 4;
    constexpr double SMALL = 0.85;
    constexpr double JUMBO = 2.8;
    constexpr int JUMBO_MAX = 3;
    constexpr int EMOJI_GAP = 1;
    constexpr std::array<double, 3> HEADING_SCALE { 1.5, 1.3, 1.15 };

    // A message of up to JUMBO_MAX emoji, standard or custom, and nothing else.
    bool is_jumbo(const markdown::Document& document)
    {
        if (document.size() != 1 || document.front().kind != Block::Kind::PARAGRAPH || document.front().quote) {
            return false;
        }

        int count = 0;
        QString text;

        auto count_text = [&] {
            if (!text.trimmed().isEmpty()) {
                int found = emoji::count_if_only_emoji(text);

                if (found == 0) {
                    return false;
                }

                count += found;
            }

            text.clear();
            return true;
        };

        for (const Run& run : document.front().runs) {
            if (run.style & markdown::EDITED) {
                continue;
            }

            if (run.style == markdown::CUSTOM_EMOJI && run.url.isEmpty() && run.spoiler < 0) {
                if (!count_text()) {
                    return false;
                }

                ++count;
                continue;
            }

            if (run.style != 0 || !run.url.isEmpty() || run.spoiler >= 0) {
                return false;
            }

            text += run.text;
        }

        return count_text() && count >= 1 && count <= JUMBO_MAX;
    }

    QColor alpha(QColor color, int value)
    {
        color.setAlpha(value);
        return color;
    }

    qreal lay_out(QTextLayout& text, int width)
    {
        QTextOption option;
        option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
        text.setTextOption(option);

        qreal height = 0;
        text.beginLayout();

        for (QTextLine line = text.createLine(); line.isValid(); line = text.createLine()) {
            line.setLineWidth(width);
            line.setPosition({ 0, height });
            height += line.height();
        }

        text.endLayout();
        return height;
    }

    struct Span {
        int start = 0;
        int length = 0;
    };

    // `from` to `to` without the `skipped` spans, which are in order.
    std::vector<Span> without(int from, int to, const std::vector<Span>& skipped)
    {
        std::vector<Span> pieces;
        int start = from;

        for (const Span& span : skipped) {
            if (span.start + span.length <= start || span.start >= to) {
                continue;
            }

            if (span.start > start) {
                pieces.push_back({ start, span.start - start });
            }

            start = std::max(start, span.start + span.length);
        }

        if (start < to) {
            pieces.push_back({ start, to - start });
        }

        return pieces;
    }

    QFont block_font(const Block& block, const QFont& base)
    {
        switch (block.kind) {
        case Block::Kind::HEADING:
            return bold_font(scaled_font(base, HEADING_SCALE.at(static_cast<std::size_t>(std::clamp(block.level, 1, 3) - 1))));
        case Block::Kind::SUBTEXT:
            return scaled_font(base, SMALL);
        case Block::Kind::CODE:
            return monospace_font();
        default:
            return base;
        }
    }

} // namespace

struct MessageText::Box {
    // Spans of the layout's text that react to the pointer.
    struct Target {
        int start = 0;
        int length = 0;
        QString url;
        bool masked = false;
        int spoiler = -1;
    };

    std::unique_ptr<QTextLayout> layout;
    QPointF origin;
    qreal height = 0;
    std::vector<Target> targets;

    // Where the block starts among the message's characters.
    int offset = 0;

    // Text that is neither highlighted nor copied: hidden spoilers and the edited note.
    std::vector<Span> skipped;

    // An emoji is a no-break space in the layout, as wide as its drawing; the drawing goes over it.
    struct Slot {
        const emoji::Emoji* emoji = nullptr;

        // A custom emoji instead: its ID, and its name between colons.
        QString custom;
        QString label;
        int spoiler = -1;
        int index = 0;
        int size = 0;
        QRectF area;
    };

    std::vector<Slot> drawings;

    // Code blocks: the tinted box around the text.
    std::optional<QRectF> frame;

    // List items: the bullet or number, and the space it is drawn in.
    QString marker;
    QRectF marker_area;
};

MessageText::MessageText(const markdown::Document& document, int width, const QFont& font, const QPalette& palette, const QSet<int>& revealed,
    CustomImage custom_image)
    : palette_ { palette }
    , revealed_ { revealed }
    , custom_image_ { std::move(custom_image) }
{
    bool jumbo = is_jumbo(document);
    QFont code_font = monospace_font();
    QColor link = palette.color(QPalette::Link);
    QColor muted = palette.color(QPalette::PlaceholderText);
    QColor text_color = palette.color(QPalette::Text);

    qreal y = 0;
    int characters = 0;
    bool previous_quote = false;

    for (const Block& block : document) {
        auto box = std::make_unique<Box>();
        bool code = block.kind == Block::Kind::CODE;
        QFont base = block_font(block, font);

        qreal indent = block.quote ? QUOTE_INDENT : 0;
        qreal text_x = indent;

        if (block.kind == Block::Kind::LIST_ITEM) {
            text_x += 4 + LIST_STEP * (block.level + 1);
        } else if (code) {
            text_x += CODE_PAD_X;
        }

        if ((block.kind == Block::Kind::HEADING || code) && y > 0) {
            y += block.kind == Block::Kind::HEADING ? HEADING_GAP : CODE_GAP;
        }

        QString text;
        QList<QTextLayout::FormatRange> formats;

        for (const Run& run : block.runs) {
            if (run.text.isEmpty()) {
                continue;
            }

            QFont run_font = jumbo && !(run.style & markdown::EDITED) ? scaled_font(base, JUMBO) : base;

            if (run.style & markdown::CODE && !code) {
                run_font.setFamily(code_font.family());
                run_font.setStyleHint(QFont::Monospace);
            }

            if (run.style & markdown::BOLD) {
                run_font = bold_font(run_font);
            }

            if (run.style & markdown::EDITED) {
                run_font = scaled_font(run_font, SMALL);
            }

            run_font.setItalic(run_font.italic() || run.style & markdown::ITALIC);
            run_font.setUnderline(run.style & markdown::UNDERLINE);
            run_font.setStrikeOut(run.style & markdown::STRIKE);

            QTextCharFormat format;
            format.setFont(run_font);

            if (block.kind == Block::Kind::SUBTEXT || run.style & markdown::EDITED) {
                format.setForeground(muted);
            }

            if (run.style & markdown::CODE && !code) {
                format.setBackground(alpha(text_color, 28));
            }

            if (!run.url.isEmpty()) {
                format.setForeground(link);
            }

            if (run.style & markdown::MENTION) {
                format.setForeground(link);
                format.setBackground(alpha(link, 36));
                format.setFont(bold_font(run_font));
            }

            if (run.spoiler >= 0) {
                bool shown = revealed.contains(run.spoiler);
                QColor cover = spoiler_cover(palette);

                format.setBackground(shown ? alpha(text_color, 28) : cover);

                if (!shown) {
                    format.setForeground(cover);
                }
            }

            int start = static_cast<int>(text.size());

            auto append = [&](QStringView piece, const QTextCharFormat& piece_format) {
                if (!piece.isEmpty()) {
                    formats.push_back({ .start = static_cast<int>(text.size()), .length = static_cast<int>(piece.size()), .format = piece_format });
                    text += piece;
                }
            };

            qsizetype copied = 0;

            if (run.style & markdown::CUSTOM_EMOJI) {
                QFontMetricsF metrics { format.font() };
                int size = static_cast<int>(std::lround(metrics.height()));
                QFont stretched = format.font();
                stretched.setLetterSpacing(QFont::AbsoluteSpacing, size + 2 * EMOJI_GAP - metrics.horizontalAdvance(QChar::Nbsp));

                QTextCharFormat placeholder = format;
                placeholder.setFont(stretched);

                box->drawings.push_back({ .emoji = nullptr, .custom = run.emoji, .label = run.text, .spoiler = run.spoiler,
                    .index = static_cast<int>(text.size()), .size = size, .area = {} });
                append(QStringView { &NBSP, 1 }, placeholder);
                copied = run.text.size();
            }

            for (const emoji::Match& match : emoji::find_all(copied > 0 ? QString { } : run.text)) {
                append(QStringView { run.text }.sliced(copied, match.start - copied), format);

                QFontMetricsF metrics { format.font() };
                int size = static_cast<int>(std::lround(metrics.height()));
                QFont stretched = format.font();
                stretched.setLetterSpacing(QFont::AbsoluteSpacing, size + 2 * EMOJI_GAP - metrics.horizontalAdvance(QChar::Nbsp));

                QTextCharFormat placeholder = format;
                placeholder.setFont(stretched);

                box->drawings.push_back({ .emoji = match.emoji, .custom = { }, .label = { }, .spoiler = run.spoiler, .index = static_cast<int>(text.size()), .size = size, .area = {} });
                append(QStringView { &NBSP, 1 }, placeholder);

                copied = match.start + match.length;
            }

            append(QStringView { run.text }.sliced(copied), format);

            int length = static_cast<int>(text.size()) - start;

            if (!run.url.isEmpty() || run.spoiler >= 0) {
                box->targets.push_back({ start, length, run.url, run.masked, run.spoiler });
            }

            if (run.style & markdown::EDITED || (run.spoiler >= 0 && !revealed.contains(run.spoiler))) {
                box->skipped.push_back({ start, length });
            }
        }

        text.replace(u'\n', QChar::LineSeparator);

        box->offset = characters;
        characters += static_cast<int>(text.size()) + 1;

        box->layout = std::make_unique<QTextLayout>(text, base);
        box->layout->setFormats(formats);

        qreal available = std::max<qreal>(20, width - text_x - (code ? CODE_PAD_X : 0));
        qreal height = lay_out(*box->layout, static_cast<int>(available));
        qreal top = y;

        box->height = height;

        if (code) {
            box->origin = { text_x, y + CODE_PAD_Y };
            box->frame = QRectF { indent, y, width - indent, height + 2 * CODE_PAD_Y };
            y += height + 2 * CODE_PAD_Y;
        } else {
            box->origin = { text_x, y };
            y += height;
        }

        for (auto& slot : box->drawings) {
            QTextLine line = box->layout->lineForTextPosition(slot.index);
            QPointF corner { box->origin.x() + line.cursorToX(slot.index) + EMOJI_GAP, box->origin.y() + line.y() + (line.height() - slot.size) / 2 };

            slot.area = QRectF { corner, QSizeF { static_cast<qreal>(slot.size), static_cast<qreal>(slot.size) } };
        }

        if (block.kind == Block::Kind::LIST_ITEM) {
            box->marker = block.number > 0 ? QString::number(block.number) + u'.' : block.level == 0 ? QStringLiteral("•") : QStringLiteral("◦");
            box->marker_area = QRectF { text_x - LIST_STEP, top, LIST_STEP - 5, height };
        }

        if (block.quote) {
            if (previous_quote) {
                bars_.back().setBottom(y);
            } else {
                bars_.push_back(QRectF { 0, top, QUOTE_BAR, y - top });
            }
        }

        previous_quote = block.quote;
        boxes_.push_back(std::move(box));
    }

    height_ = static_cast<int>(std::ceil(y));
}

MessageText::~MessageText() = default;

int MessageText::height() const noexcept
{
    return height_;
}

void MessageText::paint(QPainter& painter, QPoint origin, const QColor& color, std::optional<Range> selection, QQuickPaintedItem* viewer) const
{
    painter.save();
    painter.translate(origin);

    painter.setPen(Qt::NoPen);
    painter.setBrush(palette_.color(QPalette::PlaceholderText));

    for (const QRectF& bar : bars_) {
        painter.drawRoundedRect(bar, QUOTE_BAR / 2.0, QUOTE_BAR / 2.0);
    }

    for (const auto& box : boxes_) {
        if (box->frame) {
            painter.setPen(palette_.color(QPalette::Mid));
            painter.setBrush(alpha(palette_.color(QPalette::Text), 20));
            painter.drawRoundedRect(box->frame->adjusted(0.5, 0.5, -0.5, -0.5), 5, 5);
        }

        painter.setPen(color);

        if (!box->marker.isEmpty()) {
            painter.setFont(box->layout->font());
            painter.drawText(box->marker_area, Qt::AlignRight | Qt::AlignTop, box->marker);
        }

        QList<QTextLayout::FormatRange> highlighted;

        if (selection) {
            int size = static_cast<int>(box->layout->text().size());
            int from = std::max(selection->from - box->offset, 0);
            int to = std::min(selection->to - box->offset, size);

            QTextCharFormat format;
            format.setBackground(palette_.color(QPalette::Highlight));
            format.setForeground(palette_.color(QPalette::HighlightedText));

            for (const Span& piece : without(from, to, box->skipped)) {
                highlighted.push_back({ .start = piece.start, .length = piece.length, .format = format });
            }
        }

        box->layout->draw(&painter, box->origin, highlighted);

        for (const auto& slot : box->drawings) {
            if (slot.spoiler >= 0 && !revealed_.contains(slot.spoiler)) {
                continue;
            }

            if (slot.emoji != nullptr) {
                emoji::draw(painter, *slot.emoji, slot.area);
            } else if (custom_image_) {
                QPixmap picture = custom_image_(slot.custom, static_cast<int>(std::lround(slot.area.width())), painter.device()->devicePixelRatioF(), viewer, slot.area.translated(origin));
                painter.drawPixmap(slot.area.topLeft(), picture);
            }
        }
    }

    painter.restore();
}

int MessageText::length() const noexcept
{
    return boxes_.empty() ? 0 : boxes_.back()->offset + static_cast<int>(boxes_.back()->layout->text().size());
}

int MessageText::position_at(QPoint point, bool on_character) const
{
    if (boxes_.empty()) {
        return 0;
    }

    const Box& last = *boxes_.back();

    if (point.y() >= last.origin.y() + last.height + (last.frame ? CODE_PAD_Y : 0)) {
        return length();
    }

    // The block is the last one that starts above the point.
    const Box* found = nullptr;

    for (const auto& box : boxes_) {
        qreal top = box->frame ? box->frame->top() : box->origin.y();

        if (top <= point.y()) {
            found = box.get();
        }
    }

    if (found == nullptr) {
        return 0;
    }

    qreal y = point.y() - found->origin.y();

    int count = found->layout->lineCount();

    if (count == 0) {
        return found->offset;
    }

    QTextLine line = found->layout->lineAt(count - 1);

    for (int i = 0; i < count; ++i) {
        QTextLine candidate = found->layout->lineAt(i);

        if (y < candidate.y() + candidate.height()) {
            line = candidate;
            break;
        }
    }

    qreal x = point.x() - found->origin.x();
    int local = line.xToCursor(x, on_character ? QTextLine::CursorOnCharacter : QTextLine::CursorBetweenCharacters);

    return found->offset + std::min(local, static_cast<int>(found->layout->text().size()));
}

std::optional<MessageText::Range> MessageText::block_at(int position) const
{
    const Box* found = nullptr;

    for (const auto& box : boxes_) {
        if (box->offset <= position) {
            found = box.get();
        }
    }

    if (found == nullptr) {
        return std::nullopt;
    }

    return Range { found->offset, found->offset + static_cast<int>(found->layout->text().size()) };
}

std::optional<MessageText::Range> MessageText::word_at(int position) const
{
    std::optional<Range> block = block_at(position);

    if (!block || block->to == block->from) {
        return std::nullopt;
    }

    const Box* box = nullptr;

    for (const auto& candidate : boxes_) {
        if (candidate->offset == block->from) {
            box = candidate.get();
        }
    }

    int local = std::min(position - block->from, block->to - block->from - 1);
    QTextBoundaryFinder finder { QTextBoundaryFinder::Word, box->layout->text() };

    finder.setPosition(local);
    qsizetype start = finder.isAtBoundary() ? local : finder.toPreviousBoundary();
    qsizetype end = finder.toNextBoundary();

    return Range { block->from + static_cast<int>(start), block->from + static_cast<int>(end < 0 ? block->to - block->from : end) };
}

QString MessageText::text(Range range) const
{
    QStringList pieces;

    for (const auto& box : boxes_) {
        QString layout_text = box->layout->text();
        int size = static_cast<int>(layout_text.size());
        int from = std::max(range.from - box->offset, 0);
        int to = std::min(range.to - box->offset, size);

        QString piece;

        for (const Span& part : without(from, to, box->skipped)) {
            for (int i = part.start; i < part.start + part.length; ++i) {
                QChar c = layout_text[i];
                auto slot = std::ranges::find(box->drawings, i, &Box::Slot::index);

                if (slot != box->drawings.end()) {
                    piece += slot->emoji != nullptr ? emoji::text(*slot->emoji) : slot->label;
                } else {
                    piece += c == QChar::LineSeparator ? QChar { u'\n' } : c;
                }
            }
        }

        bool inside = range.from < box->offset && range.to > box->offset + size;

        if (piece.isEmpty() && !inside) {
            continue;
        }

        if (!piece.isEmpty() && from == 0 && !box->marker.isEmpty()) {
            piece.prepend(box->marker + u' ');
        }

        pieces.push_back(piece);
    }

    return pieces.join(u'\n');
}

std::vector<MessageText::Target> MessageText::targets() const
{
    std::vector<Target> found;

    for (const auto& box : boxes_) {
        for (const auto& target : box->targets) {
            Hit hit;

            if (target.spoiler >= 0 && !revealed_.contains(target.spoiler)) {
                hit.spoiler = target.spoiler;
            } else if (!target.url.isEmpty()) {
                hit.url = target.url;
                hit.masked = target.masked;
            } else {
                continue;
            }

            QTextLine line = box->layout->lineForTextPosition(target.start);

            if (!line.isValid()) {
                continue;
            }

            int end = std::min(target.start + target.length, line.textStart() + line.textLength());
            qreal left = line.cursorToX(target.start);
            qreal right = line.cursorToX(end);
            QRectF rect { left, line.y(), right - left, line.height() };

            found.push_back({ hit, rect.translated(box->origin) });
        }
    }

    return found;
}

QString MessageText::emoji_name_at(QPoint point) const
{
    for (const auto& box : boxes_) {
        for (const auto& slot : box->drawings) {
            if (!slot.custom.isEmpty() && slot.area.contains(point) && (slot.spoiler < 0 || revealed_.contains(slot.spoiler))) {
                return slot.label;
            }
        }
    }

    return { };
}

std::optional<MessageText::Hit> MessageText::hit(QPoint point) const
{
    for (const auto& box : boxes_) {
        QPointF local = QPointF { point } - box->origin;

        if (box->targets.empty() || local.y() < 0 || local.y() >= box->height) {
            continue;
        }

        for (int i = 0; i < box->layout->lineCount(); ++i) {
            QTextLine line = box->layout->lineAt(i);

            if (!line.naturalTextRect().contains(local)) {
                continue;
            }

            int position = line.xToCursor(local.x(), QTextLine::CursorOnCharacter);

            for (const auto& target : box->targets) {
                if (position < target.start || position >= target.start + target.length) {
                    continue;
                }

                if (target.spoiler >= 0 && !revealed_.contains(target.spoiler)) {
                    Hit spoiler;
                    spoiler.spoiler = target.spoiler;
                    return spoiler;
                }

                if (!target.url.isEmpty()) {
                    Hit link;
                    link.url = target.url;
                    link.masked = target.masked;
                    return link;
                }
            }
        }
    }

    return std::nullopt;
}

} // namespace binguschat::ui
