// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "message_text.hpp"
#include "emoji.hpp"
#include "emoji_image.hpp"
#include "style.hpp"

#include <QFontMetricsF>
#include <QPainter>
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

    // A message of up to JUMBO_MAX emoji and nothing else.
    bool is_jumbo(const markdown::Document& document)
    {
        if (document.size() != 1 || document.front().kind != Block::Kind::PARAGRAPH || document.front().quote) {
            return false;
        }

        QString text;

        for (const Run& run : document.front().runs) {
            if (run.style & markdown::EDITED) {
                continue;
            }

            if (run.style != 0 || !run.url.isEmpty() || run.spoiler >= 0) {
                return false;
            }

            text += run.text;
        }

        int count = emoji::count_if_only_emoji(text);
        return count >= 1 && count <= JUMBO_MAX;
    }

    QColor alpha(QColor color, int value)
    {
        color.setAlpha(value);
        return color;
    }

    // Lays text out within `width`; returns its height.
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

    // An emoji is a no-break space in the layout, as wide as its drawing; the drawing goes over it.
    struct Slot {
        const emoji::Emoji* emoji = nullptr;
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

MessageText::MessageText(const markdown::Document& document, int width, const QFont& font, const QPalette& palette, const QSet<int>& revealed)
    : palette_ { palette }
    , revealed_ { revealed }
{
    bool jumbo = is_jumbo(document);
    QFont code_font = monospace_font();
    QColor link = palette.color(QPalette::Link);
    QColor muted = palette.color(QPalette::PlaceholderText);
    QColor text_color = palette.color(QPalette::Text);

    qreal y = 0;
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

            for (const emoji::Match& match : emoji::find_all(run.text)) {
                append(QStringView { run.text }.sliced(copied, match.start - copied), format);

                QFontMetricsF metrics { format.font() };
                int size = static_cast<int>(std::lround(metrics.height()));
                QFont stretched = format.font();
                stretched.setLetterSpacing(QFont::AbsoluteSpacing, size + 2 * EMOJI_GAP - metrics.horizontalAdvance(QChar::Nbsp));

                QTextCharFormat placeholder = format;
                placeholder.setFont(stretched);

                box->drawings.push_back({ .emoji = match.emoji, .spoiler = run.spoiler, .index = static_cast<int>(text.size()), .size = size, .area = {} });
                append(QStringView { &NBSP, 1 }, placeholder);

                copied = match.start + match.length;
            }

            append(QStringView { run.text }.sliced(copied), format);

            int length = static_cast<int>(text.size()) - start;

            if (!run.url.isEmpty() || run.spoiler >= 0) {
                box->targets.push_back({ start, length, run.url, run.masked, run.spoiler });
            }
        }

        text.replace(u'\n', QChar::LineSeparator);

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

void MessageText::paint(QPainter& painter, QPoint origin, const QColor& color) const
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

        box->layout->draw(&painter, box->origin);

        for (const auto& slot : box->drawings) {
            if (slot.spoiler < 0 || revealed_.contains(slot.spoiler)) {
                emoji::draw(painter, *slot.emoji, slot.area);
            }
        }
    }

    painter.restore();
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
