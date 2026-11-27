// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "message_view.hpp"
#include "style.hpp"

#include "attachment_previews.hpp"
#include "avatar.hpp"
#include "emoji_image.hpp"

#include "guild_rail.hpp"
#include "message_model.hpp"

#include <QApplication>
#include <QClipboard>
#include <QDesktopServices>
#include <QElapsedTimer>
#include <QImageReader>
#include <QKeyEvent>
#include <QLocale>
#include <QMessageBox>
#include <QMovie>
#include <QPainter>
#include <QPainterPath>
#include <QPixmapCache>
#include <QScrollBar>
#include <QSet>
#include <QTimer>
#include <QToolTip>
#include <QUrl>

#include <algorithm>
#include <cmath>
#include <utility>

namespace binguschat::ui {

namespace {

    // Columns: the avatar at the left, the text beside it.
    constexpr int LEFT = 16;
    constexpr int AVATAR = 32;
    constexpr int TEXT_X = LEFT + AVATAR + 12;
    constexpr int RIGHT = 16;

    // Space above a group's first message, and above a message continuing a group.
    constexpr int GROUP_TOP = 8;
    constexpr int CONTINUE_TOP = 1;
    constexpr int BOTTOM = 2;

    // Rows whose text layout is kept; more are dropped and laid out again when drawn.
    constexpr int MAX_LAID_TEXTS = 300;

    // How close to the top before older history is asked for, in pixels.
    constexpr int OLDER_MARGIN = 300;

    // Mentions of the user, in both themes: a warm tint with a bar at the left.
    const QColor MENTION_TINT { 0xf0, 0xb2, 0x32 };

    QFont scaled(QFont font, double factor)
    {
        return scaled_font(std::move(font), factor);
    }

    QFont bold(QFont font)
    {
        font = bold_font(font);
        return font;
    }

    QColor alpha(QColor color, int value)
    {
        color.setAlpha(value);
        return color;
    }

    bool is_message(const MessageRow& row)
    {
        return row.kind == MessageRow::Kind::MESSAGE || row.kind == MessageRow::Kind::PENDING;
    }

    QString attachment_label(const AttachmentRow& attachment)
    {
        if (attachment.size <= 0) {
            return attachment.filename;
        }

        return QStringLiteral("%1  ·  %2").arg(attachment.filename, QLocale().formattedDataSize(attachment.size));
    }

    constexpr int PREVIEW_WIDTH = 400;
    constexpr int PREVIEW_HEIGHT = 300;

    // The picture fitted in the preview box and the text column, never enlarged.
    QSize preview_size(QSize image, int text_width)
    {
        QSize limit { std::min(PREVIEW_WIDTH, text_width), PREVIEW_HEIGHT };
        return image.width() <= limit.width() && image.height() <= limit.height() ? image : image.scaled(limit, Qt::KeepAspectRatio);
    }

    QPixmap preview_pixmap(const QString& path, QSize size, qreal ratio)
    {
        if (path.isEmpty()) {
            return { };
        }

        QString key = QStringLiteral("preview:%1:%2x%3:%4").arg(path).arg(size.width()).arg(size.height()).arg(ratio);
        QPixmap pixmap;

        if (QPixmapCache::find(key, &pixmap)) {
            return pixmap;
        }

        QSize pixels = (QSizeF { size } * ratio).toSize();
        QImageReader reader { path };
        reader.setAutoTransform(true);

        // Decoding at the shown size is much cheaper, but only when no rotation swaps the sides.
        if (reader.transformation() == QImageIOHandler::TransformationNone) {
            reader.setScaledSize(pixels);
        }

        QImage image = reader.read();

        if (image.isNull()) {
            return { };
        }

        pixmap = QPixmap::fromImage(image.scaled(pixels, Qt::KeepAspectRatio, Qt::SmoothTransformation));
        pixmap.setDevicePixelRatio(ratio);
        QPixmapCache::insert(key, pixmap);
        return pixmap;
    }

} // namespace

// Animated pictures play while they are drawn. One not drawn for a second (scrolled away, or the
// window hidden) stops, and starts over when it comes back.
class PreviewAnimations : public QObject {
public:
    PreviewAnimations(QWidget* viewport, QObject* parent)
        : QObject { parent }
        , viewport_ { viewport }
    {
        sweep_.setInterval(IDLE_MS);
        connect(&sweep_, &QTimer::timeout, this, [this] { sweep(); });
    }

    // The current frame fitted in `pixels`, or a null pixmap when the file is not animated.
    QPixmap frame(const QString& path, QSize pixels, qreal ratio)
    {
        if (path.isEmpty() || stills_.contains(path)) {
            return { };
        }

        QString key = QStringLiteral("%1:%2x%3").arg(path).arg(pixels.width()).arg(pixels.height());
        auto found = movies_.find(key);

        if (found == movies_.end()) {
            QImageReader reader { path };

            if (!reader.supportsAnimation() || reader.imageCount() == 1 || !reader.size().isValid()) {
                stills_.insert(path);
                return { };
            }

            auto* movie = new QMovie { path, { }, this };
            movie->setScaledSize(reader.size().scaled(pixels, Qt::KeepAspectRatio));
            connect(movie, &QMovie::frameChanged, viewport_, qOverload<>(&QWidget::update));
            movie->start();

            found = movies_.insert(key, Playing { movie, { } });

            if (!sweep_.isActive()) {
                sweep_.start();
            }
        }

        found->drawn.start();

        QPixmap frame = found->movie->currentPixmap();
        frame.setDevicePixelRatio(ratio);
        return frame;
    }

private:
    static constexpr int IDLE_MS = 1000;

    struct Playing {
        QMovie* movie = nullptr;
        QElapsedTimer drawn;
    };

    void sweep()
    {
        for (auto it = movies_.begin(); it != movies_.end();) {
            if (it->drawn.elapsed() > IDLE_MS) {
                delete it->movie;
                it = movies_.erase(it);
            } else {
                ++it;
            }
        }

        if (movies_.isEmpty()) {
            sweep_.stop();
        }
    }

    QWidget* viewport_;
    QHash<QString, Playing> movies_;
    QSet<QString> stills_;
    QTimer sweep_;
};

MessageDelegate::MessageDelegate(QListView* view)
    : QStyledItemDelegate { view }
    , view_ { view }
    , animations_ { new PreviewAnimations { view->viewport(), this } }
{
}

void MessageDelegate::paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const
{
    const auto* model = static_cast<const MessageModel*>(index.model());
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    layout(painter, option, model->row(index.row()), option.rect, nullptr);
    painter->restore();
}

QSize MessageDelegate::sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const
{
    const auto* model = static_cast<const MessageModel*>(index.model());
    const MessageRow& row = model->row(index.row());
    int width = view_->viewport()->width();

    // Measuring lays text out; do it once per row version and width.
    auto cached = heights_.constFind(row.key);

    if (cached != heights_.cend() && cached->version == row.version && cached->width == width) {
        return { width, cached->height };
    }

    int height = layout(nullptr, option, row, QRect { 0, 0, width, 0 }, nullptr);
    heights_.insert(row.key, { row.version, width, height });
    return { width, height };
}

std::optional<MessageText::Hit> MessageDelegate::text_hit(const QStyleOptionViewItem& option, const QModelIndex& index, QPoint point) const
{
    const auto* model = static_cast<const MessageModel*>(index.model());
    const MessageRow& row = model->row(index.row());

    if (!is_message(row) || row.deleted) {
        return std::nullopt;
    }

    QRect area;
    layout(nullptr, option, row, option.rect, nullptr, nullptr, &area);

    if (!area.contains(point)) {
        return std::nullopt;
    }

    return text_for(option, row, area.width())->hit(point - area.topLeft());
}

void MessageDelegate::reveal(const QString& key, int spoiler)
{
    revealed_[key].insert(spoiler);
}

bool MessageDelegate::helpEvent(QHelpEvent* event, QAbstractItemView* view, const QStyleOptionViewItem& option, const QModelIndex& index)
{
    if (event->type() == QEvent::ToolTip) {
        if (auto hit = text_hit(option, index, event->pos()); hit && !hit->url.isEmpty()) {
            QToolTip::showText(event->globalPos(), hit->url, view->viewport());
            return true;
        }
    }

    return QStyledItemDelegate::helpEvent(event, view, option, index);
}

int MessageDelegate::attachment_at(const QStyleOptionViewItem& option, const QModelIndex& index, QPoint point) const
{
    const auto* model = static_cast<const MessageModel*>(index.model());
    std::vector<QRect> rects;
    layout(nullptr, option, model->row(index.row()), option.rect, &rects);

    for (std::size_t i = 0; i < rects.size(); ++i) {
        if (rects[i].contains(point)) {
            return static_cast<int>(i);
        }
    }

    return -1;
}

bool MessageDelegate::author_at(const QStyleOptionViewItem& option, const QModelIndex& index, QPoint point) const
{
    const auto* model = static_cast<const MessageModel*>(index.model());
    std::vector<QRect> rects;
    layout(nullptr, option, model->row(index.row()), option.rect, nullptr, &rects);

    return std::ranges::any_of(rects, [point](const QRect& rect) { return rect.contains(point); });
}

void MessageDelegate::set_self_avatar(const QString& file)
{
    self_avatar_ = file;
}

void MessageDelegate::set_avatars(AvatarStore* avatars)
{
    avatars_ = avatars;
}

void MessageDelegate::set_previews(AttachmentPreviews* previews, const QString& origin)
{
    previews_ = previews;
    origin_ = origin;
}

void MessageDelegate::paint_preview(QPainter* painter, const QStyleOptionViewItem& option, const AttachmentRow& attachment, QRect box) const
{
    QString file = !attachment.local_file.isEmpty() ? attachment.local_file
        : previews_ != nullptr                      ? previews_->file(origin_, attachment.id)
                                                    : QString { };

    qreal ratio = painter->device()->devicePixelRatioF();
    QPixmap picture = animations_->frame(file, (QSizeF { box.size() } * ratio).toSize(), ratio);

    if (picture.isNull()) {
        picture = preview_pixmap(file, box.size(), ratio);
    }
    QPainterPath shape;
    shape.addRoundedRect(QRectF { box }, 6, 6);

    if (picture.isNull()) {
        // Until it downloads: the space it will take, with its name.
        painter->setPen(option.palette.color(QPalette::Mid));
        painter->setBrush(option.palette.color(QPalette::AlternateBase));
        painter->drawPath(shape);

        QFontMetrics metrics { option.font };
        painter->setFont(option.font);
        painter->setPen(option.palette.color(QPalette::PlaceholderText));
        painter->drawText(box.adjusted(8, 0, -8, 0), Qt::AlignCenter, metrics.elidedText(attachment.filename, Qt::ElideMiddle, box.width() - 16));
        return;
    }

    // An image with other proportions than the guild reported sits centered in its box.
    QSizeF shown = QSizeF { picture.size() } / picture.devicePixelRatio();
    QPointF corner { box.left() + (box.width() - shown.width()) / 2, box.top() + (box.height() - shown.height()) / 2 };

    painter->save();
    painter->setClipPath(shape);
    painter->drawPixmap(corner, picture);
    painter->restore();
}

void MessageDelegate::forget(const QString& key)
{
    heights_.remove(key);
    texts_.remove(key);
    revealed_.remove(key);
}

std::size_t MessageDelegate::cached_heights() const noexcept
{
    return static_cast<std::size_t>(heights_.size());
}

void MessageDelegate::clear_cache()
{
    heights_.clear();
    texts_.clear();
}

void MessageDelegate::clear_spoilers()
{
    revealed_.clear();
}

std::shared_ptr<const MessageText> MessageDelegate::text_for(const QStyleOptionViewItem& option, const MessageRow& row, int width) const
{
    const QPalette& palette = option.palette;
    std::size_t colors = 0;

    for (auto role : { QPalette::Text, QPalette::PlaceholderText, QPalette::Link, QPalette::Mid }) {
        colors = qHashMulti(colors, palette.color(role).rgba());
    }

    QSet<int> revealed = revealed_.value(row.key);
    auto cached = texts_.constFind(row.key);

    if (cached != texts_.cend() && cached->version == row.version && cached->width == width && cached->palette == colors
        && cached->revealed == revealed.size()) {
        return cached->text;
    }

    markdown::Document deleted;

    if (row.deleted) {
        deleted.push_back({ .runs = { markdown::styled(MessageView::tr("This message was deleted."), markdown::ITALIC) } });
    }

    // Layouts are cheap to rebuild; keeping every row's would grow with the history.
    if (texts_.size() >= MAX_LAID_TEXTS) {
        texts_.clear();
    }

    auto text = std::make_shared<const MessageText>(row.deleted ? deleted : row.document, width, option.font, palette, revealed);
    texts_.insert(row.key, { row.version, width, colors, revealed.size(), text });
    return text;
}

int MessageDelegate::layout(QPainter* painter, const QStyleOptionViewItem& option, const MessageRow& row, QRect rect, std::vector<QRect>* attachments,
    std::vector<QRect>* author, QRect* text_area) const
{
    const QPalette& palette = option.palette;
    const QFont& base = option.font;
    QFontMetrics metrics { base };
    QFont small = scaled(base, 0.85);
    QFontMetrics small_metrics { small };
    int text_left = rect.left() + TEXT_X;
    int text_width = std::max(60, rect.width() - TEXT_X - RIGHT);
    int y = rect.top();

    if (row.kind == MessageRow::Kind::OLDER) {
        int height = metrics.height() * 2 + 8;

        if (painter != nullptr) {
            painter->setFont(base);
            painter->setPen(palette.color(QPalette::PlaceholderText));
            painter->drawText(QRect { rect.left(), y, rect.width(), height }, Qt::AlignCenter, MessageView::tr("Loading older messages…"));
        }

        return height;
    }

    if (row.kind == MessageRow::Kind::START) {
        QFont title = bold(scaled(base, 1.5));
        QFontMetrics title_metrics { title };
        QString name = row.text.isEmpty() ? QString { } : QStringLiteral("#") + row.text;
        int top = y + 20;

        if (painter != nullptr) {
            painter->setFont(title);
            painter->setPen(palette.color(QPalette::Text));
            painter->drawText(QPoint { rect.left() + LEFT, top + title_metrics.ascent() },
                name.isEmpty() ? MessageView::tr("The beginning of this channel") : MessageView::tr("Welcome to %1").arg(name));

            painter->setFont(base);
            painter->setPen(palette.color(QPalette::PlaceholderText));
            painter->drawText(QPoint { rect.left() + LEFT, top + title_metrics.height() + 4 + metrics.ascent() },
                name.isEmpty() ? MessageView::tr("There are no older messages.") : MessageView::tr("This is the start of the %1 channel.").arg(name));
        }

        return 20 + title_metrics.height() + 4 + metrics.height() + 12;
    }

    // A line with the date when a new day starts.
    if (row.day_start) {
        int band = small_metrics.height() + 16;

        if (painter != nullptr) {
            QString date = QLocale().toString(row.at.date(), QLocale::LongFormat);
            int label = small_metrics.horizontalAdvance(date) + 16;
            int middle = y + band / 2;
            QColor line = palette.color(QPalette::Mid);

            painter->setPen(line);
            painter->drawLine(rect.left() + LEFT, middle, rect.center().x() - label / 2, middle);
            painter->drawLine(rect.center().x() + label / 2, middle, rect.right() - RIGHT, middle);

            painter->setFont(bold(small));
            painter->setPen(palette.color(QPalette::PlaceholderText));
            painter->drawText(QRect { rect.center().x() - label / 2, y, label, band }, Qt::AlignCenter, date);
        }

        y += band;
    }

    // The message's own area: tinted when it mentions the user, selected or hovered.
    if (painter != nullptr) {
        QRect area { rect.left(), y, rect.width(), rect.bottom() - y + 1 };
        bool selected = option.state.testFlag(QStyle::State_Selected);
        bool hovered = option.state.testFlag(QStyle::State_MouseOver);

        if (row.mentions_me) {
            painter->fillRect(area, alpha(MENTION_TINT, 38));
            painter->fillRect(QRect { area.left(), area.top(), 2, area.height() }, MENTION_TINT);
        }

        if (selected) {
            painter->fillRect(area, alpha(palette.color(QPalette::Highlight), 55));
        } else if (hovered) {
            painter->fillRect(area, alpha(palette.color(QPalette::Text), 12));
        }
    }

    y += row.group_start ? GROUP_TOP : CONTINUE_TOP;
    int avatar_bottom = y;

    // A group's first message: avatar, then the name and the time.
    if (row.group_start) {
        QFont name_font = bold(base);
        QFontMetrics name_metrics { name_font };
        avatar_bottom = y + AVATAR;

        QString name = name_metrics.elidedText(row.author, Qt::ElideRight, text_width);
        int name_width = static_cast<int>(std::ceil(emoji::text_width(QFontMetricsF { name_font }, name)));

        if (author != nullptr) {
            author->push_back(QRect { rect.left() + LEFT, y, AVATAR, AVATAR });
            author->push_back(QRect { text_left, y, name_width, name_metrics.height() });
        }

        if (painter != nullptr) {
            QRectF avatar { static_cast<double>(rect.left() + LEFT), static_cast<double>(y), AVATAR, AVATAR };

            // Only the user's own picture is known so far; everyone else has initials.
            painter->setFont(bold(base));
            // The user's own picture is the account's, which is newer than what guilds were last told.
            QString file = row.own && !self_avatar_.isEmpty() ? self_avatar_
                : avatars_ != nullptr                         ? avatars_->file(row.author_issuer, row.author_avatar)
                                                              : QString { };
            QPixmap picture = avatar_pixmap(file, AVATAR, painter->device()->devicePixelRatioF());
            paint_avatar(*painter, avatar, picture, row.author, row.author_id);

            painter->setFont(name_font);
            painter->setPen(row.author_color.isValid() ? row.author_color : palette.color(QPalette::Text));
            emoji::draw_text(*painter, QPointF { static_cast<qreal>(text_left), static_cast<qreal>(y + name_metrics.ascent()) }, name);

            int time_left = text_left + name_width + 8;
            painter->setFont(small);
            painter->setPen(palette.color(QPalette::PlaceholderText));
            painter->drawText(QPoint { time_left, y + name_metrics.ascent() }, QLocale().toString(row.at.time(), QLocale::ShortFormat));
        }

        y += name_metrics.height() + 2;
    } else if (painter != nullptr && option.state.testFlag(QStyle::State_MouseOver)) {
        // A continuing message shows its time in the margin when hovered.
        painter->setFont(small);
        painter->setPen(palette.color(QPalette::PlaceholderText));
        painter->drawText(QRect { rect.left() + 4, y, TEXT_X - 10, metrics.height() }, Qt::AlignRight | Qt::AlignVCenter,
            QLocale().toString(row.at.time(), QLocale::ShortFormat));
    }

    // The text: a deleted message says so; unsent messages are muted until the guild has them.
    if (row.deleted || !row.document.empty()) {
        std::shared_ptr<const MessageText> text = text_for(option, row, text_width);
        QPoint origin { text_left, y };

        if (painter != nullptr) {
            bool muted = row.deleted || row.kind == MessageRow::Kind::PENDING;
            text->paint(*painter, origin, palette.color(muted ? QPalette::PlaceholderText : QPalette::Text));
        }

        if (text_area != nullptr) {
            *text_area = QRect { origin, QSize { text_width, text->height() } };
        }

        y += text->height();
    }

    // Attachments: pictures as previews, other files as boxes with the name and size. Clicking one opens it.
    if (!row.deleted) {
        for (const AttachmentRow& attachment : row.attachments) {
            if (attachment.image.isValid()) {
                QRect box { QPoint { text_left, y + 4 }, preview_size(attachment.image, text_width) };

                if (attachments != nullptr) {
                    attachments->push_back(box);
                }

                if (painter != nullptr) {
                    paint_preview(painter, option, attachment, box);
                }

                y = box.bottom() + 3;
                continue;
            }

            QString label = attachment_label(attachment);
            int width = std::min(text_width, metrics.horizontalAdvance(label) + 24);
            QRect box { text_left, y + 3, width, metrics.height() + 10 };

            if (attachments != nullptr) {
                attachments->push_back(box);
            }

            if (painter != nullptr) {
                painter->setPen(palette.color(QPalette::Mid));
                painter->setBrush(palette.color(QPalette::AlternateBase));
                painter->drawRoundedRect(QRectF { box }.adjusted(0.5, 0.5, -0.5, -0.5), 4, 4);

                painter->setFont(base);
                painter->setPen(palette.color(attachment.id.isEmpty() ? QPalette::PlaceholderText : QPalette::Link));
                painter->drawText(box.adjusted(10, 0, -10, 0), Qt::AlignVCenter | Qt::AlignLeft,
                    metrics.elidedText(label, Qt::ElideMiddle, box.width() - 20));
            }

            y = box.bottom() + 1;
        }
    }

    // Unsent messages: why the last attempt failed, and what can be done.
    if (!row.failure.isEmpty()) {
        QString status = row.failed ? MessageView::tr("Not sent: %1. Right-click to retry or discard.").arg(row.failure) : row.failure;

        if (painter != nullptr) {
            painter->setFont(small);
            painter->setPen(row.failed ? error_color() : palette.color(QPalette::PlaceholderText));
            painter->drawText(QRect { text_left, y + 2, text_width, small_metrics.height() }, Qt::AlignLeft | Qt::AlignVCenter,
                small_metrics.elidedText(status, Qt::ElideRight, text_width));
        }

        y += small_metrics.height() + 2;
    }

    y = std::max(y, avatar_bottom) + BOTTOM;
    return y - rect.top();
}

MessageView::MessageView(QWidget* parent)
    : QListView { parent }
{
    model_ = new MessageModel { this };
    delegate_ = new MessageDelegate { this };

    setModel(model_);
    setItemDelegate(delegate_);

    setFrameShape(QFrame::NoFrame);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    setResizeMode(QListView::Adjust);
    setLayoutMode(QListView::SinglePass);
    setSelectionMode(QAbstractItemView::ExtendedSelection);
    setEditTriggers(QAbstractItemView::NoEditTriggers);
    setUniformItemSizes(false);

    // Heights depend on the width: QListView lays rows out again on width changes only with this.
    setWordWrap(true);
    setMouseTracking(true);
    setSpacing(0);
    setContextMenuPolicy(Qt::CustomContextMenu);
    verticalScrollBar()->setSingleStep(24);

    connect(verticalScrollBar(), &QScrollBar::valueChanged, this, [this](int value) {
        stick_ = value >= verticalScrollBar()->maximum() - 4;
        check_older();
    });

    author_timer_ = new QTimer { this };
    author_timer_->setSingleShot(true);
    connect(author_timer_, &QTimer::timeout, this, [this] { emit author_clicked(pending_author_, pending_point_); });
}

MessageModel* MessageView::messages() const noexcept
{
    return model_;
}

void MessageView::clear_messages()
{
    model_->clear();
    stick_ = true;
    delegate_->clear_spoilers();

    // Heights are kept per message; another channel has other messages.
    delegate_->clear_cache();
}

void MessageView::rowsAboutToBeRemoved(const QModelIndex& parent, int start, int end)
{
    // Rows leaving the model (deleted messages, history trimmed) take their heights with them.
    for (int row = start; row <= end; ++row) {
        delegate_->forget(model_->row(row).key);
    }

    QListView::rowsAboutToBeRemoved(parent, start, end);
}

void MessageView::set_guild(const GuildStatePtr& state)
{
    model_->set_guild(state);
}

void MessageView::set_messages(const ChannelMessagesPtr& messages)
{
    if (messages) {
        delegate_->set_previews(previews_, QString::fromStdString(messages->origin));
    }

    // Keep what the user is looking at: the bottom, or the first visible message where it is.
    bool stick = stick_;
    QString anchor;
    int offset = 0;

    if (!stick) {
        for (int row = std::max(0, indexAt({ 0, 0 }).row()); row < model_->rowCount(); ++row) {
            QRect rect = visualRect(model_->index(row));

            if (rect.top() > viewport()->height()) {
                break;
            }

            if (rect.bottom() >= 0 && is_message(model_->row(row))) {
                anchor = model_->row(row).key;
                offset = rect.top();
                break;
            }
        }
    }

    model_->set_messages(messages);
    doItemsLayout();

    int row = anchor.isEmpty() ? -1 : model_->find(anchor);

    if (stick || row < 0) {
        if (stick) {
            scroll_to_bottom();
        }
    } else {
        QRect rect = visualRect(model_->index(row));
        verticalScrollBar()->setValue(verticalScrollBar()->value() + rect.top() - offset);
    }

    check_older();
}

void MessageView::set_self_avatar(const QString& file)
{
    delegate_->set_self_avatar(file);
    viewport()->update();
}

void MessageView::set_avatars(AvatarStore* avatars)
{
    delegate_->set_avatars(avatars);
    connect(avatars, &AvatarStore::changed, viewport(), qOverload<>(&QWidget::update));
}

void MessageView::set_previews(AttachmentPreviews* previews)
{
    previews_ = previews;
    connect(previews, &AttachmentPreviews::changed, viewport(), qOverload<>(&QWidget::update));
}

MessageDelegate* MessageView::delegate() const noexcept
{
    return delegate_;
}

bool MessageView::at_bottom() const noexcept
{
    return stick_;
}

void MessageView::scroll_to_bottom()
{
    stick_ = true;
    verticalScrollBar()->setValue(verticalScrollBar()->maximum());
}

QString MessageView::selected_text() const
{
    QModelIndexList selected = selectionModel()->selectedRows();
    std::ranges::sort(selected, { }, &QModelIndex::row);

    QStringList lines;

    auto text_of = [](const MessageRow& row) {
        QString text = row.text;

        for (const AttachmentRow& attachment : row.attachments) {
            text += (text.isEmpty() ? QString { } : QStringLiteral("\n")) + attachment.filename;
        }

        return text;
    };

    for (const QModelIndex& index : selected) {
        const MessageRow& row = model_->row(index.row());

        if (!is_message(row) || row.deleted) {
            continue;
        }

        if (selected.size() == 1) {
            return text_of(row);
        }

        lines.push_back(QStringLiteral("[%1] %2: %3").arg(QLocale().toString(row.at, QLocale::ShortFormat), row.author, text_of(row)));
    }

    return lines.join(QLatin1Char('\n'));
}

void MessageView::updateGeometries()
{
    QListView::updateGeometries();

    // Layout changes (new rows, another width) keep the bottom in view when the user was there.
    if (stick_) {
        verticalScrollBar()->setValue(verticalScrollBar()->maximum());
    }
}

void MessageView::keyPressEvent(QKeyEvent* event)
{
    if (event->matches(QKeySequence::Copy)) {
        QString text = selected_text();

        if (!text.isEmpty()) {
            QApplication::clipboard()->setText(text);
        }

        event->accept();
        return;
    }

    QListView::keyPressEvent(event);
}

void MessageView::mouseMoveEvent(QMouseEvent* event)
{
    QListView::mouseMoveEvent(event);

    QPoint point = event->position().toPoint();

    if (attachment_under(point, nullptr) >= 0 || author_under(point, nullptr) || text_under(point, nullptr)) {
        viewport()->setCursor(Qt::PointingHandCursor);
    } else {
        viewport()->unsetCursor();
    }
}

void MessageView::mouseReleaseEvent(QMouseEvent* event)
{
    QModelIndex index;
    QModelIndex author_index;
    bool left = event->button() == Qt::LeftButton;
    int attachment = left ? attachment_under(event->position().toPoint(), &index) : -1;
    bool author = left && author_under(event->position().toPoint(), &author_index);
    QModelIndex text_index;
    std::optional<MessageText::Hit> hit = left ? text_under(event->position().toPoint(), &text_index) : std::nullopt;

    QListView::mouseReleaseEvent(event);

    if (std::exchange(ignore_release_, false)) {
        return;
    }

    if (author) {
        pending_author_ = model_->row(author_index.row()).author_id;
        pending_point_ = event->globalPosition().toPoint();
        author_timer_->start(QApplication::doubleClickInterval());
        return;
    }

    if (hit) {
        if (hit->spoiler >= 0) {
            delegate_->reveal(model_->row(text_index.row()).key, hit->spoiler);
            viewport()->update();
        } else {
            open_link(hit->url, hit->masked);
        }

        return;
    }

    if (attachment >= 0) {
        const AttachmentRow& file = model_->row(index.row()).attachments.at(attachment);

        // Unsent files have no ID yet; there is nothing to fetch.
        if (!file.id.isEmpty()) {
            emit attachment_clicked(file.id, file.filename);
        }
    }
}

void MessageView::changeEvent(QEvent* event)
{
    QListView::changeEvent(event);

    if (event->type() == QEvent::FontChange || event->type() == QEvent::StyleChange || event->type() == QEvent::PaletteChange) {
        delegate_->clear_cache();
        scheduleDelayedItemsLayout();
    }
}

void MessageView::dataChanged(const QModelIndex& top_left, const QModelIndex& bottom_right, const QList<int>& roles)
{
    QListView::dataChanged(top_left, bottom_right, roles);

    // Changed rows may be taller or shorter now.
    scheduleDelayedItemsLayout();
}

void MessageView::check_older()
{
    if (model_->rowCount() == 0 || model_->row(0).kind != MessageRow::Kind::OLDER) {
        return;
    }

    if (visualRect(model_->index(0)).bottom() >= -OLDER_MARGIN) {
        emit older_requested();
    }
}

QString MessageView::link_at(QPoint point) const
{
    auto hit = text_under(point, nullptr);
    return hit ? hit->url : QString { };
}

void MessageView::open_link(const QString& url, bool confirm)
{
    if (confirm) {
        QMessageBox box { QMessageBox::Question, tr("Open Link"), tr("Open %1?").arg(url), QMessageBox::Open | QMessageBox::Cancel, this };
        box.setTextFormat(Qt::PlainText);
        box.setDefaultButton(QMessageBox::Cancel);

        if (box.exec() != QMessageBox::Open) {
            return;
        }
    }

    QDesktopServices::openUrl(QUrl { url });
}

int MessageView::attachment_under(QPoint point, QModelIndex* index) const
{
    QModelIndex found = indexAt(point);

    if (!found.isValid() || model_->row(found.row()).attachments.isEmpty()) {
        return -1;
    }

    QStyleOptionViewItem option;
    initViewItemOption(&option);
    option.rect = visualRect(found);

    if (index != nullptr) {
        *index = found;
    }

    return delegate_->attachment_at(option, found, point);
}

std::optional<MessageText::Hit> MessageView::text_under(QPoint point, QModelIndex* index) const
{
    QModelIndex found = indexAt(point);

    if (!found.isValid() || model_->row(found.row()).document.empty()) {
        return std::nullopt;
    }

    QStyleOptionViewItem option;
    initViewItemOption(&option);
    option.rect = visualRect(found);

    if (index != nullptr) {
        *index = found;
    }

    return delegate_->text_hit(option, found, point);
}

void MessageView::mouseDoubleClickEvent(QMouseEvent* event)
{
    QModelIndex author_index;

    if (event->button() == Qt::LeftButton && author_under(event->position().toPoint(), &author_index)) {
        author_timer_->stop();
        ignore_release_ = true;
        emit author_opened(model_->row(author_index.row()).author_id);
        event->accept();
        return;
    }

    QListView::mouseDoubleClickEvent(event);
}

bool MessageView::author_under(QPoint point, QModelIndex* index) const
{
    QModelIndex found = indexAt(point);

    if (!found.isValid() || !model_->row(found.row()).group_start || model_->row(found.row()).author_id.isEmpty()) {
        return false;
    }

    QStyleOptionViewItem option;
    initViewItemOption(&option);
    option.rect = visualRect(found);

    if (index != nullptr) {
        *index = found;
    }

    return delegate_->author_at(option, found, point);
}

} // namespace binguschat::ui
