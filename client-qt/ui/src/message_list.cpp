// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "message_list.hpp"

#include "emoji_markup.hpp"
#include "linked_images.hpp"

#include <QFocusEvent>
#include <QQuickItem>
#include <QClipboard>
#include <QFontMetricsF>
#include <QGuiApplication>
#include <QLocale>
#include <QPalette>
#include <QStyleHints>
#include <QTextLayout>
#include <QtMath>

#include <algorithm>
#include <chrono>
#include <limits>
#include <ranges>
#include <utility>

namespace binguschat::ui {

namespace {

    // How long a message shown from elsewhere (a search result) stays highlighted.
    constexpr std::chrono::milliseconds FLASH_TIME { 2000 };

    // How long the width holds still before rows off the view measure again.
    constexpr std::chrono::milliseconds WIDTH_SETTLE_TIME { 150 };

    bool is_message(const MessageRow& row)
    {
        return row.kind == MessageRow::Kind::MESSAGE || row.kind == MessageRow::Kind::PENDING;
    }

    bool has_text(const MessageRow& row)
    {
        return is_message(row) && !row.deleted && row.has_text();
    }

    // The lines a wrapped text takes, at most `most`.
    int line_count(const QString& text, const QFont& font, int width, int most)
    {
        QTextOption option;
        option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
        int lines = 0;

        for (const QString& paragraph : text.split(u'\n')) {
            QTextLayout layout { paragraph, font };
            layout.setTextOption(option);
            layout.beginLayout();

            for (QTextLine line = layout.createLine(); line.isValid() && lines < most; line = layout.createLine()) {
                line.setLineWidth(width);
                ++lines;
            }

            layout.endLayout();
        }

        return std::min(lines, most);
    }

} // namespace

MessageList::MessageList(QObject* parent, bool browsing)
    : QObject { parent }
    , model_ { new MessageModel { this } }
    , browsing_ { browsing }
{
    flash_timer_.setSingleShot(true);
    flash_timer_.setInterval(FLASH_TIME);

    width_settled_.setSingleShot(true);
    width_settled_.setInterval(WIDTH_SETTLE_TIME);
    connect(&width_settled_, &QTimer::timeout, this, &MessageList::heights_invalid);

    connect(&flash_timer_, &QTimer::timeout, this, [this] {
        flash_key_.clear();
        emit flash_key_changed();
    });

    // Rows leaving the model (deleted messages, history trimmed) take what was kept for them along.
    connect(model_, &QAbstractItemModel::rowsAboutToBeRemoved, this, [this](const QModelIndex&, int first, int last) {
        for (int row = first; row <= last; ++row) {
            const QString& key = model_->row(row).key;

            if ((anchor_ && anchor_->key == key) || (focus_ && focus_->key == key)) {
                anchor_.reset();
                focus_.reset();
            }

            texts_.remove(key);
            revealed_.remove(key);
        }
    });

    connect(model_, &QAbstractItemModel::rowsRemoved, this, [this] { sync_selection(); });
    connect(model_, &QAbstractItemModel::rowsInserted, this, [this] { sync_selection(); });
}

MessageModel* MessageList::model() const noexcept
{
    return model_;
}

void MessageList::clear()
{
    anchor_.reset();
    focus_.reset();
    model_->clear();
    revealed_.clear();
    texts_.clear();
    set_current_key({ });
    sync_selection();
    emit cleared();
}

void MessageList::set_messages(const ChannelMessagesPtr& messages, const QString& reveal)
{
    const ChannelMessagesPtr& shown = model_->messages();
    bool had_newer = shown && shown->has_newer;

    emit replacing();
    model_->set_messages(messages);
    emit replaced(model_->find(reveal) >= 0 ? reveal : QString { }, had_newer, messages && messages->has_newer);

    if (!reveal.isEmpty() && model_->find(reveal) >= 0) {
        this->reveal(reveal);
    }
}

void MessageList::set_links(LinkedImages* links)
{
    model_->set_links(links);

    connect(links, &LinkedImages::changed, this, [this] {
        const ChannelMessagesPtr& shown = model_->messages();
        bool newer = shown && shown->has_newer;

        emit replacing();
        model_->update_links();
        emit replaced({ }, newer, newer);
    });
}

void MessageList::set_found(const QList<FoundMessage>& messages, bool more, const QRegularExpression& highlight)
{
    emit replacing();
    model_->set_found(messages, more, highlight);
    emit replaced({ }, false, false);
}

void MessageList::choose(const QString& key)
{
    if (const MessageRow* row = row_of(key); row != nullptr && row->kind == MessageRow::Kind::MESSAGE) {
        emit chosen(row->id);
    }
}

void MessageList::set_status(const QString& status, bool failed)
{
    if (status != status_ || failed != status_failed_) {
        status_ = status;
        status_failed_ = failed;
        emit status_changed();
    }
}

void MessageList::reveal(const QString& key)
{
    if (model_->find(key) < 0) {
        return;
    }

    emit reveal_requested(key, true);

    flash_key_ = key;
    emit flash_key_changed();
    flash_timer_.start();
}

void MessageList::select(const QString& key)
{
    if (model_->find(key) < 0) {
        return;
    }

    set_current_key(key);
    emit reveal_requested(key, false);
}

int MessageList::text_width() const noexcept
{
    return text_width_;
}

void MessageList::set_text_width(int width)
{
    if (width != text_width_) {
        text_width_ = width;
        ++generation_;
        heights_.clear();
        emit texts_changed();
        width_settled_.start();
    }
}

QFont MessageList::text_font() const
{
    return font_;
}

void MessageList::set_text_font(const QFont& font)
{
    if (font != font_) {
        font_ = font;
        texts_invalid();
    }
}

QVariantMap MessageList::row_metrics() const
{
    return row_metrics_;
}

void MessageList::set_row_metrics(const QVariantMap& metrics)
{
    if (metrics != row_metrics_) {
        row_metrics_ = metrics;
        texts_invalid();
    }
}

qint64 MessageList::layout_generation() const noexcept
{
    return static_cast<qint64>(height_generation_);
}

int MessageList::metric(const char* name) const
{
    return qCeil(row_metrics_.value(QLatin1StringView { name }).toReal());
}

void MessageList::change(QColor& field, const QColor& color)
{
    if (color != field) {
        field = color;
        texts_invalid();
    }
}

void MessageList::set_text_color(const QColor& color)
{
    change(text_color_, color);
}

void MessageList::set_quiet_color(const QColor& color)
{
    change(quiet_color_, color);
}

void MessageList::set_link_color(const QColor& color)
{
    change(link_color_, color);
}

void MessageList::set_line_color(const QColor& color)
{
    change(line_color_, color);
}

void MessageList::set_surface_color(const QColor& color)
{
    change(surface_color_, color);
}

void MessageList::set_selection_color(const QColor& color)
{
    change(selection_color_, color);
}

void MessageList::set_on_selection_color(const QColor& color)
{
    change(on_selection_color_, color);
}

QString MessageList::current_key() const
{
    return current_key_;
}

void MessageList::set_current_key(const QString& key)
{
    if (key != current_key_) {
        current_key_ = key;
        emit current_key_changed();
    }
}

QString MessageList::flash_key() const
{
    return flash_key_;
}

void MessageList::texts_invalid()
{
    ++generation_;
    heights_.clear();
    emit texts_changed();
    heights_invalid();
}

void MessageList::heights_invalid()
{
    width_settled_.stop();
    ++height_generation_;
    emit heights_changed();
}

const MessageRow* MessageList::row_of(const QString& key) const
{
    int index = model_->find(key);
    return index < 0 ? nullptr : &model_->row(index);
}

void MessageList::set_custom_image(MessageText::CustomImage image)
{
    custom_image_ = std::move(image);
}

void MessageList::custom_images_changed()
{
    emit pictures_changed();
}

std::shared_ptr<const MessageText> MessageList::text_of(const QString& key) const
{
    const MessageRow* row = row_of(key);

    if (row == nullptr || !is_message(*row) || (!row->deleted && !row->has_text())) {
        return nullptr;
    }

    QSet<int> revealed = revealed_.value(key);
    const Laid* cached = texts_.object(key);

    if (cached != nullptr && cached->version == row->version && cached->generation == generation_ && cached->revealed == revealed.size()) {
        return cached->text;
    }

    markdown::Document shown;

    if (row->deleted) {
        shown.push_back({ .runs = { markdown::styled(qtTrId("message.message_deleted"), markdown::ITALIC) } });
    } else if (row->document) {
        shown = *row->document;
    }

    if (row->edited) {
        markdown::mark_edited(shown, qtTrId("message.edited_mark"));
    }

    QPalette palette;
    palette.setColor(QPalette::Text, text_color_);
    palette.setColor(QPalette::PlaceholderText, quiet_color_);
    palette.setColor(QPalette::Link, link_color_);
    palette.setColor(QPalette::Mid, line_color_);
    palette.setColor(QPalette::Base, surface_color_);
    palette.setColor(QPalette::Highlight, selection_color_);
    palette.setColor(QPalette::HighlightedText, on_selection_color_);

    auto text = std::make_shared<const MessageText>(shown, std::max(1, text_width_), font_, palette, revealed, custom_image_);
    texts_.insert(key, new Laid { row->version, generation_, revealed.size(), text });
    return text;
}

std::optional<MessageText::Range> MessageList::selection_of(const QString& key) const
{
    auto found = selection_.constFind(key);
    return found == selection_.cend() ? std::nullopt : std::optional { *found };
}

bool MessageList::has_selection() const noexcept
{
    return !selection_.isEmpty();
}

int MessageList::double_click_interval()
{
    return QGuiApplication::styleHints()->mouseDoubleClickInterval();
}

int MessageList::drag_distance()
{
    return QGuiApplication::styleHints()->startDragDistance();
}

int MessageList::wheel_lines()
{
    return QGuiApplication::styleHints()->wheelScrollLines();
}

QString MessageList::selected_text() const
{
    QStringList parts;
    QList<const MessageRow*> authors;

    for (int index = 0; index < model_->rowCount(); ++index) {
        const MessageRow& row = model_->row(index);
        auto range = selection_.constFind(row.key);

        if (range == selection_.cend()) {
            continue;
        }

        std::shared_ptr<const MessageText> text = text_of(row.key);

        if (text == nullptr) {
            continue;
        }

        if (QString part = text->text(*range); !part.isEmpty()) {
            parts.push_back(part);
            authors.push_back(&row);
        }
    }

    if (parts.size() <= 1) {
        return parts.value(0);
    }

    for (qsizetype i = 0; i < parts.size(); ++i) {
        const MessageRow& row = *authors[i];
        parts[i] = QStringLiteral("[%1] %2: %3").arg(QLocale().toString(row.at, QLocale::ShortFormat), row.author, parts[i]);
    }

    return parts.join(u'\n');
}

int MessageList::index_of(const QString& key) const
{
    return model_->find(key);
}

int MessageList::height_of(const QString& key) const
{
    const MessageRow* row = row_of(key);

    if (row == nullptr) {
        return 0;
    }

    qsizetype revealed = revealed_.value(key).size();
    auto cached = heights_.constFind(key);

    if (cached != heights_.cend() && cached->version == row->version && cached->generation == generation_ && cached->revealed == revealed) {
        return cached->value;
    }

    // Rows that left the window leave their heights behind.
    if (heights_.size() > model_->rowCount() * 2) {
        heights_.clear();
    }

    int value = measure(*row);
    heights_.insert(key, Height { row->version, generation_, revealed, value });
    return value;
}

int MessageList::video_height(QSize size, int room) const
{
    qreal fit = std::min(room / qreal(size.width()), metric("preview_height") / qreal(size.height()));
    return std::max(metric("video_height"), qRound(size.height() * fit));
}

// Follows MessageItem.qml: the day line, then the reply line, the header or the pin sentence, the
// text, the attachments, the link previews, the reactions and the status, one gap apart.
int MessageList::measure(const MessageRow& row) const
{
    using Kind = MessageRow::Kind;

    if (row.kind == Kind::START) {
        return metric("start");
    }

    if (row.kind == Kind::OLDER || row.kind == Kind::NEWER) {
        return metric("loading");
    }

    int gap = metric("gap");
    bool message = is_message(row);
    int column = 0;
    int parts = 0;
    int header_top = -1;

    auto add = [&](int height) {
        column += (parts > 0 ? gap : 0) + height;
        ++parts;
    };

    if (message && row.reply) {
        add(metric("reply"));
    }

    if (message && row.group_start) {
        header_top = parts > 0 ? column + gap : 0;
        add(metric("name"));
    }

    if (row.kind == Kind::PIN) {
        add(metric("sentence"));
    }

    if (message && (row.deleted || row.has_text())) {
        std::shared_ptr<const MessageText> text = text_of(row.key);
        add(text ? text->height() : 0);
    }

    if (message && !row.deleted && !row.attachments.isEmpty()) {
        int files = 0;

        for (const AttachmentRow& attachment : row.attachments) {
            int height = metric("file");

            if (attachment.video.isValid()) {
                height = video_height(attachment.video, std::min(metric("preview_width"), text_width_));
            } else if (attachment.image.isValid() && attachment.image.width() > 0 && attachment.image.height() > 0) {
                qreal fit = std::min({ 1.0, std::min(metric("preview_width"), text_width_) / qreal(attachment.image.width()),
                    metric("preview_height") / qreal(attachment.image.height()) });
                height = qRound(attachment.image.height() * fit);
            }

            files += (files > 0 ? gap : 0) + height;
        }

        add(files);
    }

    if (message && !row.embeds.isEmpty()) {
        QFont title_font = row_metrics_.value(QStringLiteral("title_font")).value<QFont>();
        int padding = metric("embed_padding");
        int width = std::min(text_width_, metric("preview_width") + padding * 2) - padding * 2;
        int cards = 0;

        for (const EmbedRow& embed : row.embeds) {
            int height = metric("status");

            if (!embed.title.isEmpty()) {
                height += gap + line_count(embed.title, title_font, width, metric("embed_title_lines")) * metric("body");
            }

            if (!embed.description.isEmpty()) {
                height += gap + line_count(embed.description, font_, width, metric("embed_lines")) * metric("body");
            }

            if (!embed.video.isEmpty()) {
                height += gap + video_height(embed.size, width);
            } else if (embed.blocked) {
                height += gap + metric("file");
            } else if (embed.size.isValid()) {
                height += gap + qRound(embed.size.height() * std::min({ 1.0, width / qreal(embed.size.width()), metric("preview_height") / qreal(embed.size.height()) }));
            }

            cards += (cards > 0 ? gap : 0) + height + padding * 2;
        }

        add(cards);
    }

    // The chips wrap like words, the add button last.
    if (message && !row.reactions.isEmpty()) {
        QFontMetricsF count_font { row_metrics_.value(QStringLiteral("count_font")).value<QFont>() };
        QFontMetricsF emoji_font { font_ };
        int chip = metric("chip");
        qreal gap_between = metric("chip_gap");
        qreal spacing = metric("chip_spacing");
        qreal padding = metric("chip_padding");
        qreal icon = metric("chip_icon");
        qreal line = 0;
        int lines = 1;

        auto place = [&](qreal width) {
            if (line > 0 && line + gap_between + width > text_width_) {
                ++lines;
                line = width;
            } else {
                line += (line > 0 ? gap_between : 0) + width;
            }
        };

        for (const ReactionChip& reaction : row.reactions) {
            qreal picture = EmojiMarkup::source(reaction.emoji).isEmpty() && !reaction.emoji.startsWith(QLatin1String("custom:")) ? emoji_font.horizontalAdvance(reaction.emoji) : icon;
            place(picture + spacing + count_font.horizontalAdvance(QLocale().toString(reaction.count)) + padding * 2);
        }

        place(chip + padding);
        add(lines * chip + (lines - 1) * static_cast<int>(gap_between));
    }

    if (row.failed || !row.failure.isEmpty()) {
        add(metric("status"));
    }

    int top = row.group_start || row.kind == Kind::PIN ? metric("group_top") : 0;
    int body = std::max(top + column, header_top >= 0 ? top + header_top + metric("avatar") : 0) + metric("bottom");
    return (row.day_start ? metric("day") : 0) + body;
}

QString MessageList::key_at(int index) const
{
    return index >= 0 && index < model_->rowCount() ? model_->row(index).key : QString { };
}

bool MessageList::is_entry(int index) const
{
    if (index < 0 || index >= model_->rowCount()) {
        return false;
    }

    const MessageRow& row = model_->row(index);
    return is_message(row) || row.kind == MessageRow::Kind::PIN;
}

void MessageList::scroll_to_bottom()
{
    emit bottom_requested();
}

QString MessageList::plain_text(const MessageRow& row)
{
    QString text = row.text;

    for (const AttachmentRow& attachment : row.attachments) {
        if (attachment.link.isEmpty()) {
            text += (text.isEmpty() ? QString { } : QStringLiteral("\n")) + attachment.filename;
        }
    }

    return text;
}

QVariantMap MessageList::hit(const QString& key, QPointF point) const
{
    const MessageRow* row = row_of(key);
    std::shared_ptr<const MessageText> text = row != nullptr && has_text(*row) ? text_of(key) : nullptr;

    if (text == nullptr || point.x() < 0 || point.y() < 0 || point.y() >= text->height()) {
        return { };
    }

    std::optional<MessageText::Hit> found = text->hit(point.toPoint());

    if (!found) {
        QString name = text->emoji_name_at(point.toPoint());
        return name.isEmpty() ? QVariantMap { } : QVariantMap { { QStringLiteral("tip"), name } };
    }

    return {
        { QStringLiteral("url"), found->url },
        { QStringLiteral("masked"), found->masked },
        { QStringLiteral("spoiler"), found->spoiler },
    };
}

QVariantList MessageList::targets(const QString& key) const
{
    const MessageRow* row = row_of(key);
    std::shared_ptr<const MessageText> text = row != nullptr && has_text(*row) ? text_of(key) : nullptr;
    QVariantList list;

    if (text == nullptr) {
        return list;
    }

    for (const MessageText::Target& target : text->targets()) {
        list.push_back(QVariantMap {
            { QStringLiteral("url"), target.hit.url },
            { QStringLiteral("masked"), target.hit.masked },
            { QStringLiteral("spoiler"), target.hit.spoiler },
            { QStringLiteral("x"), target.rect.x() },
            { QStringLiteral("y"), target.rect.y() },
            { QStringLiteral("width"), target.rect.width() },
            { QStringLiteral("height"), target.rect.height() },
        });
    }

    return list;
}

QString MessageList::spoken(const QString& key) const
{
    const MessageRow* row = row_of(key);

    if (row == nullptr) {
        return { };
    }

    QString time = QLocale().toString(row->at, QLocale::ShortFormat);

    if (row->kind == MessageRow::Kind::PIN) {
        return qtTrId("message.pinned_message").arg(row->author, time);
    }

    if (!is_message(*row)) {
        return { };
    }

    QStringList parts { row->author, time };

    // Hidden spoilers are left out of the text, as when copying, and only counted.
    if (row->deleted) {
        parts.push_back(qtTrId("message.message_deleted"));
    } else if (std::shared_ptr<const MessageText> text = text_of(key); text != nullptr) {
        parts.push_back(text->text({ 0, text->length() }));

        auto hidden = std::ranges::count_if(text->targets(), [](const MessageText::Target& target) { return target.hit.spoiler >= 0; });

        if (hidden > 0) {
            parts.push_back(qtTrId("message.hidden_spoilers", static_cast<int>(hidden)));
        }
    }

    for (const AttachmentRow& attachment : row->attachments) {
        parts.push_back((attachment.video.isValid() ? qtTrId("message.video") : attachment.link.isEmpty() ? qtTrId("message.attachment") : qtTrId("message.image")).arg(attachment.filename));
    }

    for (const EmbedRow& embed : row->embeds) {
        parts.push_back(qtTrId("message.preview").arg(embed.site, embed.title));
    }

    for (const ReactionChip& chip : row->reactions) {
        parts.push_back(qtTrId("message.reactions", chip.count).arg(chip.emoji));
    }

    if (row->edited && !row->deleted) {
        parts.push_back(qtTrId("message.edited_word"));
    }

    if (!row->failure.isEmpty()) {
        parts.push_back(row->failure);
    }

    return parts.join(QStringLiteral(", "));
}

bool MessageList::tab(bool forward)
{
    tab_kept_ = false;
    emit tab_pressed(forward);
    return tab_kept_;
}

void MessageList::watch_focus(QQuickItem* item)
{
    item->installEventFilter(this);
}

bool MessageList::eventFilter(QObject* watched, QEvent* event)
{
    if (event->type() == QEvent::FocusIn) {
        Qt::FocusReason reason = static_cast<QFocusEvent*>(event)->reason();

        // After the scene has the focus too, so the message can take it.
        if (reason == Qt::TabFocusReason || reason == Qt::BacktabFocusReason) {
            QMetaObject::invokeMethod(this, &MessageList::focus_entered, Qt::QueuedConnection);
        }
    }

    return QObject::eventFilter(watched, event);
}

void MessageList::keep_tab()
{
    tab_kept_ = true;
}

int MessageList::position(const QString& key, QPointF point, bool clamp, bool on_character) const
{
    const MessageRow* row = row_of(key);

    if (row == nullptr || !has_text(*row)) {
        return clamp ? 0 : -1;
    }

    std::shared_ptr<const MessageText> text = text_of(key);

    if (clamp) {
        if (point.y() < 0) {
            return 0;
        }

        if (point.y() >= text->height()) {
            return text->length();
        }
    } else if (point.x() < 0 || point.y() < 0 || point.x() >= text_width_ || point.y() >= text->height()) {
        return -1;
    }

    return text->position_at(point.toPoint(), on_character);
}

void MessageList::press(const QString& key, int position, bool extend)
{
    if (extend && anchor_) {
        focus_ = Cursor { key, position };
    } else {
        anchor_ = Cursor { key, position };
        focus_ = anchor_;
    }

    sync_selection();
}

void MessageList::extend(const QString& key, int position)
{
    if (anchor_) {
        focus_ = Cursor { key, position };
        sync_selection();
    }
}

bool MessageList::select_unit(const QString& key, int position, bool block)
{
    std::shared_ptr<const MessageText> text = position < 0 ? nullptr : text_of(key);

    if (!text) {
        return false;
    }

    std::optional<MessageText::Range> range = block ? text->block_at(position) : text->word_at(position);

    if (!range) {
        return false;
    }

    anchor_ = Cursor { key, range->from };
    focus_ = Cursor { key, range->to };
    sync_selection();
    return true;
}

bool MessageList::selection_contains(const QString& key, int position) const
{
    auto range = selection_.constFind(key);
    return range != selection_.cend() && position >= range->from && position <= range->to;
}

void MessageList::clear_selection()
{
    if (!anchor_ && !focus_ && selection_.isEmpty()) {
        return;
    }

    anchor_.reset();
    focus_.reset();
    sync_selection();
}

void MessageList::copy() const
{
    if (QString text = selected_text(); !text.isEmpty()) {
        QGuiApplication::clipboard()->setText(text);
    }
}

void MessageList::sync_selection()
{
    QHash<QString, MessageText::Range> selection;

    if (anchor_ && focus_ && *anchor_ != *focus_) {
        int from_row = model_->find(anchor_->key);
        int to_row = model_->find(focus_->key);

        if (from_row >= 0 && to_row >= 0) {
            Cursor from = *anchor_;
            Cursor to = *focus_;

            if (from_row > to_row || (from_row == to_row && from.position > to.position)) {
                std::swap(from_row, to_row);
                std::swap(from, to);
            }

            for (int index = from_row; index <= to_row; ++index) {
                const MessageRow& row = model_->row(index);

                if (is_message(row) && !row.deleted) {
                    selection.insert(row.key, { index == from_row ? from.position : 0, index == to_row ? to.position : std::numeric_limits<int>::max() });
                }
            }
        }
    }

    auto same = [](const MessageText::Range& a, const MessageText::Range& b) { return a.from == b.from && a.to == b.to; };
    bool changed = selection.size() != selection_.size();

    for (auto it = selection.cbegin(); !changed && it != selection.cend(); ++it) {
        auto old = selection_.constFind(it.key());
        changed = old == selection_.cend() || !same(*old, it.value());
    }

    if (changed) {
        selection_ = std::move(selection);
        emit selection_changed();
    }
}

void MessageList::reveal_spoiler(const QString& key, int spoiler)
{
    revealed_[key].insert(spoiler);
    emit texts_changed();
    heights_invalid();
}

void MessageList::open_link(const QString& url, bool masked)
{
    emit link_opened(url, masked);
}

void MessageList::near_top()
{
    if (model_->rowCount() > 0 && model_->row(0).kind == MessageRow::Kind::OLDER) {
        emit older_requested();
    }
}

void MessageList::near_bottom()
{
    int last = model_->rowCount() - 1;

    if (last >= 0 && model_->row(last).kind == MessageRow::Kind::NEWER) {
        emit newer_requested();
    }
}

void MessageList::to_latest()
{
    if (const ChannelMessagesPtr& shown = model_->messages(); shown && shown->has_newer) {
        emit latest_requested();
    }
}

void MessageList::click_attachment(const QString& key, int attachment)
{
    const MessageRow* row = row_of(key);

    if (row == nullptr || attachment < 0 || attachment >= row->attachments.size()) {
        return;
    }

    const AttachmentRow& file = row->attachments.at(attachment);

    if (file.blocked) {
        // A copy: the row changes.
        model_->links()->allow(QString { file.link });
    } else if (file.image.isValid()) {
        emit picture_clicked(key, attachment);
    } else if (QString item = MessageModel::video_item(file); !item.isEmpty() && video_ != nullptr) {
        emit video_clicked({ item, { }, file.id, { } });
    } else if (!file.id.isEmpty()) {
        // Unsent files have no ID yet; there is nothing to fetch.
        emit attachment_clicked(file.id, file.hash, file.filename);
    }
}

void MessageList::click_embed_picture(const QString& key, int embed)
{
    const MessageRow* row = row_of(key);

    if (row == nullptr || embed < 0 || embed >= row->embeds.size()) {
        return;
    }

    // A copy: the row changes.
    EmbedRow shown = row->embeds.at(embed);

    if (!shown.video.isEmpty() && video_ != nullptr) {
        emit video_clicked({ MessageModel::video_item(*row, shown), { }, { }, shown.video });
    } else if (shown.blocked) {
        model_->links()->allow(shown.image);
    } else {
        open_link(shown.url, false);
    }
}

void MessageList::save_attachment(const QString& key, int attachment)
{
    const MessageRow* row = row_of(key);

    if (row != nullptr && attachment >= 0 && attachment < row->attachments.size()) {
        const AttachmentRow& file = row->attachments.at(attachment);
        emit attachment_clicked(file.id, file.hash, file.filename);
    }
}

void MessageList::toggle_saved_gif(const QString& key, int attachment)
{
    if (const MessageRow* row = row_of(key)) {
        model_->toggle_saved_gif(*row, attachment);
    }
}

void MessageList::click_author(const QString& key, QPointF point)
{
    if (const MessageRow* row = row_of(key); row != nullptr && !row->author_id.isEmpty()) {
        emit author_clicked(row->author_id, point);
    }
}

void MessageList::open_author(const QString& key)
{
    if (const MessageRow* row = row_of(key); row != nullptr && !row->author_id.isEmpty()) {
        emit author_opened(row->author_id);
    }
}

void MessageList::click_reply(const QString& key)
{
    if (const MessageRow* row = row_of(key); row != nullptr && row->reply) {
        emit reply_clicked(row->reply->id, row->reply->cursor);
    }
}

void MessageList::click_reaction(const QString& key, int reaction, QPointF point)
{
    const MessageRow* row = row_of(key);

    if (row == nullptr || reaction < 0 || reaction > row->reactions.size()) {
        return;
    }

    if (reaction == row->reactions.size()) {
        emit add_reaction_clicked(row->id, point);
    } else {
        const ReactionChip& chip = row->reactions.at(reaction);
        emit reaction_clicked(row->id, chip.emoji, !chip.me);
    }
}

void MessageList::request_menu(const QString& key, const QString& link, QPointF point)
{
    if (row_of(key) != nullptr) {
        set_current_key(key);
        emit menu_requested(key, link, point);
    }
}

} // namespace binguschat::ui
