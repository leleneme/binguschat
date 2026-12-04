// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "message_view.hpp"
#include "style.hpp"

#include "attachment_previews.hpp"
#include "avatar.hpp"
#include "emoji.hpp"
#include "emoji_image.hpp"

#include "guild_rail.hpp"
#include "icons.hpp"
#include "message_model.hpp"

#include <QApplication>
#include <QClipboard>
#include <QCursor>
#include <QDesktopServices>
#include <QElapsedTimer>
#include <QFile>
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
#include <chrono>
#include <ranges>
#include <cmath>
#include <limits>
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

    // Dragging a selection past the view's edge scrolls this often.
    constexpr int SCROLL_INTERVAL = 25;

    // How close to either end before more history is asked for, in pixels.
    constexpr int PAGE_MARGIN = 300;

    // How long a message shown from elsewhere (a search result) stays highlighted.
    constexpr std::chrono::milliseconds FLASH_TIME { 2000 };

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

    // Reaction chips, shaped and colored like the composer's emoji button.
    constexpr int CHIP_GAP = 4;
    constexpr int CHIP_PADDING = 8;
    constexpr int CHIP_RADIUS = 5;
    constexpr int CHIP_ICON = 16;

    // A chip the user reacted with: an accent border over a light accent tint, in both themes.
    constexpr int ACTIVE_TINT = 40;

    void paint_chip(QPainter& painter, QRect box, bool active, bool hovered, const ControlColors& colors)
    {
        QRectF frame = QRectF { box }.adjusted(0.5, 0.5, -0.5, -0.5);

        if (active) {
            painter.setPen(colors.accent);
            painter.setBrush(alpha(colors.accent, ACTIVE_TINT));
        } else {
            QLinearGradient fill { frame.topLeft(), frame.bottomLeft() };
            fill.setColorAt(0, colors.top);
            fill.setColorAt(1, colors.bottom);

            painter.setPen(hovered ? colors.hover_line : colors.line);
            painter.setBrush(fill);
        }

        painter.drawRoundedRect(frame, CHIP_RADIUS, CHIP_RADIUS);
    }

    // The emoji's first shortcode, for tooltips; empty when the client does not know it.
    QString shortcode_of(const QString& text)
    {
        auto match = emoji::match_at(text, 0);

        if (!match || match->length != text.size()) {
            return { };
        }

        auto names = emoji::shortcodes(*match->emoji);
        return names.empty() ? QString { } : QStringLiteral(":%1:").arg(QString::fromUtf8(names.front().data(), static_cast<qsizetype>(names.front().size())));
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
        // Files that are there but cannot be decoded, so they are not read again on every paint.
        static QSet<QString> broken;

        if (path.isEmpty() || broken.contains(path)) {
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
            if (QFile::exists(path)) {
                broken.insert(path);
            }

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
    // Tooltips ask about empty space below the rows too.
    if (!index.isValid()) {
        return std::nullopt;
    }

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

std::optional<int> MessageDelegate::text_position(const QStyleOptionViewItem& option, const QModelIndex& index, QPoint point, bool clamp,
    bool on_character) const
{
    if (!index.isValid()) {
        return clamp ? std::optional<int> { 0 } : std::nullopt;
    }

    const auto* model = static_cast<const MessageModel*>(index.model());
    const MessageRow& row = model->row(index.row());

    if (!is_message(row) || row.deleted || row.document.empty()) {
        return clamp ? std::optional<int> { 0 } : std::nullopt;
    }

    QRect area;
    layout(nullptr, option, row, option.rect, nullptr, nullptr, &area);

    std::shared_ptr<const MessageText> text = text_for(option, row, area.width());

    if (clamp) {
        if (point.y() < area.top()) {
            return 0;
        }

        if (point.y() > area.bottom()) {
            return text->length();
        }
    } else if (!area.contains(point)) {
        return std::nullopt;
    }

    return text->position_at(point - area.topLeft(), on_character);
}

std::shared_ptr<const MessageText> MessageDelegate::text_of(const QStyleOptionViewItem& option, const MessageRow& row) const
{
    if (!is_message(row) || row.deleted || row.document.empty()) {
        return nullptr;
    }

    return text_for(option, row, std::max(60, view_->viewport()->width() - TEXT_X - RIGHT));
}

void MessageDelegate::set_selection(QHash<QString, MessageText::Range> selection)
{
    selection_ = std::move(selection);
}

void MessageDelegate::reveal(const QString& key, int spoiler)
{
    revealed_[key].insert(spoiler);
}

void MessageDelegate::flash(const QString& key)
{
    flash_ = key;
}

bool MessageDelegate::helpEvent(QHelpEvent* event, QAbstractItemView* view, const QStyleOptionViewItem& option, const QModelIndex& index)
{
    if (event->type() == QEvent::ToolTip && index.isValid()) {
        const MessageRow& row = static_cast<const MessageModel*>(index.model())->row(index.row());

        if (int reaction = reaction_at(option, index, event->pos()); reaction >= 0) {
            QString tip;

            if (reaction == row.reactions.size()) {
                tip = MessageView::tr("Add Reaction");
            } else {
                const ReactionChip& chip = row.reactions.at(reaction);
                QString name = shortcode_of(chip.emoji);
                QString who = chip.me ? MessageView::tr("You and %n other(s) reacted", nullptr, chip.count - 1)
                                      : MessageView::tr("%n member(s) reacted", nullptr, chip.count);

                if (chip.me && chip.count == 1) {
                    who = MessageView::tr("You reacted");
                }

                tip = name.isEmpty() ? who : QStringLiteral("%1 %2").arg(who, MessageView::tr("with %1").arg(name));
            }

            QToolTip::showText(event->globalPos(), tip, view->viewport());
            return true;
        }
    }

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

bool MessageDelegate::reply_at(const QStyleOptionViewItem& option, const QModelIndex& index, QPoint point) const
{
    const auto* model = static_cast<const MessageModel*>(index.model());
    QRect rect;
    layout(nullptr, option, model->row(index.row()), option.rect, nullptr, nullptr, nullptr, &rect);

    return rect.contains(point);
}

bool MessageDelegate::pins_link_at(const QStyleOptionViewItem& option, const QModelIndex& index, QPoint point) const
{
    const auto* model = static_cast<const MessageModel*>(index.model());
    QRect rect;
    layout(nullptr, option, model->row(index.row()), option.rect, nullptr, nullptr, nullptr, nullptr, nullptr, &rect);

    return rect.contains(point);
}

int MessageDelegate::reaction_at(const QStyleOptionViewItem& option, const QModelIndex& index, QPoint point) const
{
    const MessageRow& row = static_cast<const MessageModel*>(index.model())->row(index.row());

    if (row.reactions.isEmpty()) {
        return -1;
    }

    std::vector<QRect> rects;
    layout(nullptr, option, row, option.rect, nullptr, nullptr, nullptr, nullptr, &rects);

    auto found = std::ranges::find_if(rects, [point](const QRect& rect) { return rect.contains(point); });
    return found == rects.end() ? -1 : static_cast<int>(found - rects.begin());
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
    std::vector<QRect>* author, QRect* text_area, QRect* reply, std::vector<QRect>* reactions, QRect* pins) const
{
    const QPalette& palette = option.palette;
    const QFont& base = option.font;
    QFontMetrics metrics { base };
    QFont small = scaled(base, 0.85);
    QFontMetrics small_metrics { small };
    int text_left = rect.left() + TEXT_X;
    int text_width = std::max(60, rect.width() - TEXT_X - RIGHT);
    int y = rect.top();

    if (row.kind == MessageRow::Kind::OLDER || row.kind == MessageRow::Kind::NEWER) {
        int height = metrics.height() * 2 + 8;

        if (painter != nullptr) {
            painter->setFont(base);
            painter->setPen(palette.color(QPalette::PlaceholderText));
            painter->drawText(QRect { rect.left(), y, rect.width(), height }, Qt::AlignCenter,
                row.kind == MessageRow::Kind::OLDER ? MessageView::tr("Loading older messages…") : MessageView::tr("Loading newer messages…"));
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
        bool selected = option.state.testFlag(QStyle::State_Selected) && selection_.isEmpty();
        bool hovered = option.state.testFlag(QStyle::State_MouseOver);

        if (row.mentions_me) {
            painter->fillRect(area, alpha(MENTION_TINT, 38));
            painter->fillRect(QRect { area.left(), area.top(), 2, area.height() }, MENTION_TINT);
        }

        if (!flash_.isEmpty() && row.key == flash_) {
            painter->fillRect(area, alpha(palette.color(QPalette::Highlight), 45));
        }

        if (selected) {
            painter->fillRect(area, alpha(palette.color(QPalette::Highlight), 55));
        } else if (hovered) {
            painter->fillRect(area, alpha(palette.color(QPalette::Text), 12));
        }
    }

    if (row.kind == MessageRow::Kind::PIN) {
        return layout_pin(painter, option, row, rect, y, author, reply, pins) - rect.top();
    }

    y += row.group_start ? GROUP_TOP : CONTINUE_TOP;

    // A reply: an arrow, the answered message's author and how it starts, on one line.
    if (row.reply) {
        const ReplyLine& line = *row.reply;
        QFont name_font = bold(small);
        QFontMetricsF name_metrics { name_font };
        QFontMetricsF text_metrics { small };
        int height = small_metrics.height() + 4;
        int icon = small_metrics.ascent();
        int icon_left = text_left - icon - 6;
        int baseline = y + (height - small_metrics.height()) / 2 + small_metrics.ascent();

        QString name = line.notice.isEmpty() ? emoji::elided_text(name_metrics, line.author, text_width / 2.0) : QString { };
        int name_width = name.isEmpty() ? 0 : static_cast<int>(std::ceil(emoji::text_width(name_metrics, name))) + 6;
        QString text = emoji::elided_text(text_metrics, line.notice.isEmpty() ? line.text : line.notice, text_width - name_width);
        int text_width_used = static_cast<int>(std::ceil(emoji::text_width(text_metrics, text)));

        if (reply != nullptr) {
            *reply = QRect { icon_left, y, text_left + name_width + text_width_used - icon_left, height };
        }

        if (painter != nullptr) {
            QColor muted = palette.color(QPalette::PlaceholderText);
            qreal ratio = painter->device()->devicePixelRatioF();
            painter->drawPixmap(QPoint { icon_left, y + (height - icon) / 2 }, feather_pixmap(QStringLiteral("corner-up-left"), icon, muted, ratio));

            if (!name.isEmpty()) {
                painter->setFont(name_font);
                painter->setPen(line.author_color.isValid() ? line.author_color : palette.color(QPalette::Text));
                emoji::draw_text(*painter, QPointF { static_cast<qreal>(text_left), static_cast<qreal>(baseline) }, name);
            }

            QFont text_font = small;
            text_font.setItalic(!line.notice.isEmpty());
            painter->setFont(text_font);
            painter->setPen(line.notice.isEmpty() ? alpha(palette.color(QPalette::Text), 190) : muted);
            emoji::draw_text(*painter, QPointF { static_cast<qreal>(text_left + name_width), static_cast<qreal>(baseline) }, text);
        }

        y += height;
    }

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
            auto selected = selection_.constFind(row.key);

            text->paint(*painter, origin, palette.color(muted ? QPalette::PlaceholderText : QPalette::Text),
                selected == selection_.cend() ? std::nullopt : std::optional { *selected });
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

    // Reactions: a chip per emoji with its count, wrapping like words, then a button to add another.
    if (!row.reactions.isEmpty()) {
        QFont count_font = bold(small);
        QFontMetricsF count_metrics { count_font };
        QFontMetricsF emoji_metrics { base };
        int chip_height = metrics.height() + 6;
        int x = text_left;
        int top = y + CHIP_GAP;

        auto place = [&](int width) {
            if (x > text_left && x + width > text_left + text_width) {
                x = text_left;
                top += chip_height + CHIP_GAP;
            }

            QRect box { x, top, width, chip_height };
            x += width + CHIP_GAP;
            return box;
        };

        bool hovered = painter != nullptr && option.state.testFlag(QStyle::State_MouseOver);
        QPoint pointer = hovered ? view_->viewport()->mapFromGlobal(QCursor::pos()) : QPoint { -1, -1 };
        ControlColors colors = control_colors();

        for (const ReactionChip& chip : row.reactions) {
            QString count = QLocale().toString(chip.count);
            int emoji_width = static_cast<int>(std::ceil(emoji::text_width(emoji_metrics, chip.emoji)));
            int count_width = static_cast<int>(std::ceil(count_metrics.horizontalAdvance(count)));
            QRect box = place(CHIP_PADDING + emoji_width + 5 + count_width + CHIP_PADDING);

            if (reactions != nullptr) {
                reactions->push_back(box);
            }

            if (painter != nullptr) {
                paint_chip(*painter, box, chip.me, box.contains(pointer), colors);

                painter->setFont(base);
                painter->setPen(palette.color(QPalette::Text));
                int baseline = box.top() + (chip_height - metrics.height()) / 2 + metrics.ascent();
                emoji::draw_text(*painter, QPointF { static_cast<qreal>(box.left() + CHIP_PADDING), static_cast<qreal>(baseline) }, chip.emoji);

                painter->setFont(count_font);
                painter->setPen(chip.me ? colors.accent : palette.color(QPalette::PlaceholderText));
                painter->drawText(QRect { box.right() - CHIP_PADDING - count_width, box.top(), count_width + 1, chip_height },
                    Qt::AlignCenter, count);
            }
        }

        QRect add = place(chip_height + 8);

        if (reactions != nullptr) {
            reactions->push_back(add);
        }

        if (painter != nullptr) {
            bool over = add.contains(pointer);
            paint_chip(*painter, add, false, over, colors);

            QRect icon { 0, 0, CHIP_ICON, CHIP_ICON };
            icon.moveCenter(add.center());
            QColor color = palette.color(over ? QPalette::ButtonText : QPalette::PlaceholderText);
            painter->drawPixmap(icon, feather_pixmap(QStringLiteral("smile"), CHIP_ICON, color, painter->device()->devicePixelRatioF()));
        }

        y = top + chip_height + 1;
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

int MessageDelegate::layout_pin(QPainter* painter, const QStyleOptionViewItem& option, const MessageRow& row, QRect rect, int y,
    std::vector<QRect>* author, QRect* reply, QRect* pins) const
{
    enum class Link { NONE, AUTHOR, MESSAGE, PINS };

    // `space`: a space comes before it, unless it starts a line.
    struct Piece {
        QString text;
        QFont font;
        QColor color;
        Link link = Link::NONE;
        bool space = true;
    };

    const QPalette& palette = option.palette;
    QFont base = option.font;
    QFont strong = bold(base);
    QColor muted = palette.color(QPalette::PlaceholderText);
    QColor text = palette.color(QPalette::Text);
    QFontMetrics metrics { base };
    int line_height = metrics.height();
    int text_left = rect.left() + TEXT_X;
    int right = rect.right() - RIGHT;

    y += GROUP_TOP;

    // Words wrap; the name and the links stay whole. Without a pinned message to show, "a message" is plain.
    std::vector<Piece> pieces;
    QString sentence = MessageView::tr("%1 pinned %2 in this channel. See all %3.");
    bool space = false;

    auto add_words = [&](const QString& words) {
        const QStringList split = words.split(u' ');

        for (qsizetype i = 0; i < split.size(); ++i) {
            space = space || i > 0;

            if (!split[i].isEmpty()) {
                pieces.push_back({ split[i], base, muted, Link::NONE, space });
                space = false;
            }
        }
    };

    auto add_filler = [&](const QString& filler, QFont font, QColor color, Link link) {
        pieces.push_back({ filler, std::move(font), color, link, space });
        space = false;
    };

    qsizetype from = 0;

    for (qsizetype at = sentence.indexOf(u'%'); at >= 0 && at + 1 < sentence.size(); at = sentence.indexOf(u'%', at + 1)) {
        int number = sentence[at + 1].digitValue();

        if (number < 1 || number > 3) {
            continue;
        }

        add_words(sentence.mid(from, at - from));

        if (number == 1) {
            add_filler(row.author, strong, row.author_color.isValid() ? row.author_color : text, Link::AUTHOR);
        } else if (number == 2) {
            add_filler(MessageView::tr("a message"), row.reply ? strong : base, row.reply ? text : muted, row.reply ? Link::MESSAGE : Link::NONE);
        } else {
            add_filler(MessageView::tr("pinned messages"), strong, text, Link::PINS);
        }

        from = at + 2;
    }

    add_words(sentence.mid(from));

    int x = text_left;
    int line = 0;
    int space_width = metrics.horizontalAdvance(u' ');

    for (const Piece& piece : pieces) {
        int width = static_cast<int>(std::ceil(emoji::text_width(QFontMetricsF { piece.font }, piece.text)));
        int gap = piece.space && x > text_left ? space_width : 0;

        if (x > text_left && x + gap + width > right) {
            ++line;
            x = text_left;
            gap = 0;
        }

        x += gap;
        QRect box { x, y + line * line_height, width, line_height };

        if (painter != nullptr) {
            painter->setFont(piece.font);
            painter->setPen(piece.color);
            emoji::draw_text(*painter, QPointF { static_cast<qreal>(x), static_cast<qreal>(box.top() + metrics.ascent()) }, piece.text);
        }

        if (piece.link == Link::AUTHOR && author != nullptr) {
            author->push_back(box);
        } else if (piece.link == Link::MESSAGE && reply != nullptr) {
            *reply = box;
        } else if (piece.link == Link::PINS && pins != nullptr) {
            *pins = box;
        }

        x += width;
    }

    // The time, small and muted, after the sentence.
    QFont small = scaled(base, 0.85);
    QString time = QLocale().toString(row.at.time(), QLocale::ShortFormat);
    int time_width = QFontMetrics { small }.horizontalAdvance(time);
    int gap = 8;

    if (x + gap + time_width > right) {
        ++line;
        x = text_left;
        gap = 0;
    }

    if (painter != nullptr) {
        painter->setFont(small);
        painter->setPen(muted);
        painter->drawText(QPoint { x + gap, y + line * line_height + metrics.ascent() }, time);

        // The pin in the avatar's column, beside the first line.
        int icon = metrics.ascent() + 2;
        qreal ratio = painter->device()->devicePixelRatioF();
        painter->drawPixmap(QPoint { rect.left() + LEFT + (AVATAR - icon) / 2, y + (line_height - icon) / 2 },
            feather_pixmap(QStringLiteral("pin"), icon, muted, ratio));
    }

    return y + (line + 1) * line_height + GROUP_TOP / 2 + BOTTOM;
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
        if (adjusting_) {
            return;
        }

        stick_ = value >= verticalScrollBar()->maximum() - 4;
        check_older();
        check_newer();
    });

    author_timer_ = new QTimer { this };
    author_timer_->setSingleShot(true);
    connect(author_timer_, &QTimer::timeout, this, [this] { emit author_clicked(pending_author_, pending_point_); });

    flash_timer_ = new QTimer { this };
    flash_timer_->setSingleShot(true);
    flash_timer_->setInterval(FLASH_TIME);
    connect(flash_timer_, &QTimer::timeout, this, [this] {
        delegate_->flash({ });
        viewport()->update();
    });

    scroll_timer_ = new QTimer { this };
    scroll_timer_->setInterval(SCROLL_INTERVAL);
    connect(scroll_timer_, &QTimer::timeout, this, [this] { scroll_selecting(); });

    connect(model_, &QAbstractItemModel::rowsInserted, this, [this] { sync_selection(); });
    connect(model_, &QAbstractItemModel::rowsRemoved, this, [this] { sync_selection(); });
    connect(model_, &QAbstractItemModel::modelReset, this, [this] { clear_text_selection(); });
}

MessageModel* MessageView::messages() const noexcept
{
    return model_;
}

void MessageView::clear_messages()
{
    clear_text_selection();
    model_->clear();
    stick_ = true;
    newer_space_ = 0;
    delegate_->clear_spoilers();

    // Heights are kept per message; another channel has other messages.
    delegate_->clear_cache();
}

void MessageView::rowsAboutToBeRemoved(const QModelIndex& parent, int start, int end)
{
    // Rows leaving the model (deleted messages, history trimmed) take their heights with them.
    for (int row = start; row <= end; ++row) {
        const QString& key = model_->row(row).key;

        if ((anchor_ && anchor_->key == key) || (focus_ && focus_->key == key)) {
            clear_text_selection();
        }

        delegate_->forget(key);
    }

    QListView::rowsAboutToBeRemoved(parent, start, end);
}

void MessageView::set_guild(const GuildStatePtr& state)
{
    model_->set_guild(state);
}

void MessageView::set_messages(const ChannelMessagesPtr& messages, const QString& reveal)
{
    if (messages) {
        delegate_->set_previews(previews_, QString::fromStdString(messages->origin));
    }

    // Keep what the user is looking at: the bottom, or the first visible message where it is. The bottom
    // of a window with newer history and no space kept for it is where the newer page goes in, not a
    // place to follow.
    const ChannelMessagesPtr& shown = model_->messages();
    bool stick = stick_ && reveal.isEmpty() && !(shown && shown->has_newer && newer_space_ == 0);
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

    // The last message that stays, and what is below it now.
    int kept = -1;
    int below = 0;

    if (messages && messages->has_newer) {
        for (const auto& message : messages->messages | std::views::reverse) {
            if (kept = model_->find(QStringLiteral("m:") + QString::fromStdString(message.id)); kept >= 0) {
                below = space_below(kept);
                break;
            }
        }
    }

    QString kept_key = kept >= 0 ? model_->row(kept).key : QString { };

    model_->set_messages(messages);
    doItemsLayout();

    if (!messages || !messages->has_newer || !reveal.isEmpty()) {
        newer_space_ = 0;
    } else if (int now = kept_key.isEmpty() ? -1 : model_->find(kept_key); now >= 0) {
        newer_space_ = std::max(0, newer_space_ + below - space_below(now));
    }

    updateGeometries();

    if (!reveal.isEmpty() && model_->find(reveal) >= 0) {
        this->reveal(reveal);
        return;
    }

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
    check_newer();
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

void MessageView::reveal(const QString& key)
{
    int row = model_->find(key);

    if (row < 0) {
        return;
    }

    stick_ = false;
    adjusting_ = true;
    scrollTo(model_->index(row), QAbstractItemView::PositionAtCenter);
    adjusting_ = false;

    delegate_->flash(key);
    flash_timer_->start();
    viewport()->update();

    check_older();
    check_newer();
}

void MessageView::scroll_to_bottom()
{
    stick_ = true;
    verticalScrollBar()->setValue(verticalScrollBar()->maximum());
    check_newer();
}

QString MessageView::plain_text(const MessageRow& row)
{
    QString text = row.text;

    for (const AttachmentRow& attachment : row.attachments) {
        text += (text.isEmpty() ? QString { } : QStringLiteral("\n")) + attachment.filename;
    }

    return text;
}

QString MessageView::selected_text() const
{
    QStringList parts;
    QList<const MessageRow*> authors;

    for (int row = 0; row < model_->rowCount(); ++row) {
        const MessageRow& message = model_->row(row);
        auto range = selection_.constFind(message.key);

        if (range == selection_.cend()) {
            continue;
        }

        std::shared_ptr<const MessageText> text = delegate_->text_of(option_for(model_->index(row)), message);

        if (text == nullptr) {
            continue;
        }

        if (QString part = text->text(*range); !part.isEmpty()) {
            parts.push_back(part);
            authors.push_back(&message);
        }
    }

    if (parts.size() <= 1) {
        return parts.value(0);
    }

    for (qsizetype i = 0; i < parts.size(); ++i) {
        const MessageRow& message = *authors[i];
        parts[i] = QStringLiteral("[%1] %2: %3").arg(QLocale().toString(message.at, QLocale::ShortFormat), message.author, parts[i]);
    }

    return parts.join(u'\n');
}

bool MessageView::has_text_selection() const noexcept
{
    return !selection_.isEmpty();
}

void MessageView::clear_text_selection()
{
    pressed_ = false;
    dragged_ = false;
    scroll_timer_->stop();

    if (!anchor_ && !focus_ && selection_.isEmpty()) {
        return;
    }

    anchor_.reset();
    focus_.reset();
    sync_selection();
}

QStyleOptionViewItem MessageView::option_for(const QModelIndex& index) const
{
    QStyleOptionViewItem option;
    initViewItemOption(&option);
    option.rect = visualRect(index);
    return option;
}

std::optional<MessageView::Cursor> MessageView::cursor_at(QPoint point, bool clamp, bool on_character) const
{
    if (clamp) {
        point.setX(std::clamp(point.x(), 0, std::max(0, viewport()->width() - 1)));
    }

    QModelIndex index = indexAt(point);

    // Past the first or last row, the nearest end of the text.
    if (!index.isValid()) {
        if (!clamp || model_->rowCount() == 0) {
            return std::nullopt;
        }

        index = model_->index(point.y() < 0 ? 0 : model_->rowCount() - 1);
        QRect rect = visualRect(index);
        point.setY(point.y() < 0 ? rect.top() - 1 : rect.bottom() + 1);
    }

    std::optional<int> position = delegate_->text_position(option_for(index), index, point, clamp, on_character);

    if (!position) {
        return std::nullopt;
    }

    return Cursor { model_->row(index.row()).key, *position };
}

bool MessageView::selection_contains(const Cursor& cursor) const
{
    auto range = selection_.constFind(cursor.key);
    return range != selection_.cend() && cursor.position >= range->from && cursor.position <= range->to;
}

bool MessageView::select_unit(QPoint point)
{
    auto cursor = cursor_at(point, false, true);

    if (!cursor) {
        return false;
    }

    bool repeated = word_clicked_.isValid() && word_clicked_.elapsed() <= QApplication::doubleClickInterval()
        && (point - word_point_).manhattanLength() <= QApplication::startDragDistance();

    QModelIndex index = model_->index(model_->find(cursor->key));
    std::shared_ptr<const MessageText> text = delegate_->text_of(option_for(index), model_->row(index.row()));
    std::optional<MessageText::Range> range = repeated ? text->block_at(cursor->position) : text->word_at(cursor->position);

    if (!range) {
        return false;
    }

    anchor_ = Cursor { cursor->key, range->from };
    focus_ = Cursor { cursor->key, range->to };
    pressed_ = false;
    sync_selection();

    if (repeated) {
        word_clicked_.invalidate();
    } else {
        word_clicked_.start();
        word_point_ = point;
    }

    return true;
}

void MessageView::extend_selection(QPoint point)
{
    last_point_ = point;

    if (auto cursor = cursor_at(point, true)) {
        focus_ = cursor;
        sync_selection();
    }
}

void MessageView::scroll_selecting()
{
    if (!pressed_ || !dragged_) {
        scroll_timer_->stop();
        return;
    }

    int height = viewport()->height();
    int distance = last_point_.y() < 0 ? last_point_.y() : last_point_.y() >= height ? last_point_.y() - height + 1 : 0;

    if (distance == 0) {
        scroll_timer_->stop();
        return;
    }

    int step = std::min(4 + std::abs(distance) / 3, 60);
    verticalScrollBar()->setValue(verticalScrollBar()->value() + (distance < 0 ? -step : step));
    extend_selection(last_point_);
}

void MessageView::sync_selection()
{
    selection_.clear();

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

            for (int row = from_row; row <= to_row; ++row) {
                const MessageRow& message = model_->row(row);

                if (is_message(message) && !message.deleted) {
                    selection_.insert(message.key, { row == from_row ? from.position : 0, row == to_row ? to.position : std::numeric_limits<int>::max() });
                }
            }
        }
    }

    delegate_->set_selection(selection_);
    viewport()->update();
}

void MessageView::updateGeometries()
{
    QScrollBar* bar = verticalScrollBar();
    int value = bar->value();

    adjusting_ = true;
    QListView::updateGeometries();

    if (newer_space_ > 0) {
        bar->setMaximum(bar->maximum() + newer_space_);
        bar->setValue(value);
    }

    adjusting_ = false;
    stick_ = stick_ || bar->value() >= bar->maximum() - 4;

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

    if (event->key() == Qt::Key_Escape && (has_text_selection() || anchor_)) {
        clear_text_selection();
        event->accept();
        return;
    }

    QListView::keyPressEvent(event);
}

void MessageView::mousePressEvent(QMouseEvent* event)
{
    QPoint point = event->position().toPoint();

    if (event->button() != Qt::LeftButton) {
        std::optional<Cursor> cursor = cursor_at(point, false, true);

        if (!cursor || !selection_contains(*cursor)) {
            clear_text_selection();
        }

        QListView::mousePressEvent(event);
        return;
    }

    setFocus(Qt::MouseFocusReason);
    selectionModel()->clearSelection();

    if (QModelIndex index = indexAt(point); index.isValid()) {
        selectionModel()->setCurrentIndex(index, QItemSelectionModel::NoUpdate);
    }

    pressed_ = false;
    dragged_ = false;
    press_point_ = point;
    last_point_ = point;

    // A click soon after a double click selects the whole block.
    if (word_clicked_.isValid() && word_clicked_.elapsed() <= QApplication::doubleClickInterval() && select_unit(point)) {
        ignore_release_ = true;
        event->accept();
        return;
    }

    if (author_under(point, nullptr) || reply_under(point, nullptr) || pins_link_under(point) || attachment_under(point, nullptr) >= 0
        || reaction_under(point, nullptr) >= 0) {
        clear_text_selection();
        return;
    }

    std::optional<Cursor> cursor = cursor_at(point, false);

    if (!cursor) {
        clear_text_selection();
        return;
    }

    if (event->modifiers().testFlag(Qt::ShiftModifier) && anchor_) {
        focus_ = cursor;
        ignore_release_ = true;
    } else {
        anchor_ = cursor;
        focus_ = cursor;
    }

    pressed_ = true;
    sync_selection();
}

void MessageView::mouseMoveEvent(QMouseEvent* event)
{
    QListView::mouseMoveEvent(event);

    QPoint point = event->position().toPoint();
    QModelIndex reaction_index;
    int reaction = reaction_under(point, &reaction_index);
    QString reaction_row = reaction >= 0 ? model_->row(reaction_index.row()).key : QString { };

    if (reaction_row != hovered_row_ || reaction != hovered_reaction_) {
        hovered_row_ = reaction_row;
        hovered_reaction_ = reaction;
        viewport()->update();
    }

    if (pressed_ && event->buttons().testFlag(Qt::LeftButton)) {
        if (!dragged_ && (point - press_point_).manhattanLength() >= QApplication::startDragDistance()) {
            dragged_ = true;
        }

        if (dragged_) {
            extend_selection(point);

            if (point.y() < 0 || point.y() >= viewport()->height()) {
                scroll_timer_->start();
            }
        }

        viewport()->setCursor(Qt::IBeamCursor);
        return;
    }

    if (reaction >= 0 || attachment_under(point, nullptr) >= 0 || author_under(point, nullptr) || reply_under(point, nullptr) || pins_link_under(point)
        || text_under(point, nullptr)) {
        viewport()->setCursor(Qt::PointingHandCursor);
    } else if (cursor_at(point, false)) {
        viewport()->setCursor(Qt::IBeamCursor);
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
    QModelIndex reply_index;
    bool reply = left && reply_under(event->position().toPoint(), &reply_index);
    bool pins = left && pins_link_under(event->position().toPoint());
    QModelIndex text_index;
    std::optional<MessageText::Hit> hit = left ? text_under(event->position().toPoint(), &text_index) : std::nullopt;
    QModelIndex reaction_index;
    int reaction = left ? reaction_under(event->position().toPoint(), &reaction_index) : -1;

    QListView::mouseReleaseEvent(event);

    bool dragged = std::exchange(dragged_, false);
    pressed_ = false;
    scroll_timer_->stop();

    if (std::exchange(ignore_release_, false) || dragged) {
        return;
    }

    if (reaction >= 0) {
        const MessageRow& row = model_->row(reaction_index.row());

        if (reaction == row.reactions.size()) {
            emit add_reaction_clicked(row.id, event->globalPosition().toPoint());
        } else {
            const ReactionChip& chip = row.reactions.at(reaction);
            emit reaction_clicked(row.id, chip.emoji, !chip.me);
        }

        return;
    }

    if (reply) {
        const ReplyLine& line = *model_->row(reply_index.row()).reply;
        emit reply_clicked(line.id, line.cursor);
        return;
    }

    if (pins) {
        emit pins_requested();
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

        if (file.image.isValid()) {
            const MessageRow& row = model_->row(index.row());
            QString caption = QStringLiteral("%1  ·  %2").arg(row.author, QLocale().toString(row.at, QLocale::ShortFormat));

            emit picture_clicked({ file.id, file.filename, file.local_file, file.image, caption });
        } else if (!file.id.isEmpty()) {
            // Unsent files have no ID yet; there is nothing to fetch.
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

    if (visualRect(model_->index(0)).bottom() >= -PAGE_MARGIN) {
        emit older_requested();
    }
}

void MessageView::check_newer()
{
    int last = model_->rowCount() - 1;

    if (last < 0 || model_->row(last).kind != MessageRow::Kind::NEWER || !isVisible()) {
        return;
    }

    // Scrolled into the space kept for newer messages: back to the latest. Without that space (shown from
    // elsewhere), the next page.
    if (stick_ && newer_space_ > 0) {
        emit latest_requested();
    } else if (visualRect(model_->index(last)).top() <= viewport()->height() + PAGE_MARGIN) {
        emit newer_requested();
    }
}

int MessageView::space_below(int row) const
{
    return visualRect(model_->index(model_->rowCount() - 1)).bottom() - visualRect(model_->index(row)).bottom();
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

    if (event->button() == Qt::LeftButton && select_unit(event->position().toPoint())) {
        ignore_release_ = true;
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

int MessageView::reaction_under(QPoint point, QModelIndex* index) const
{
    QModelIndex found = indexAt(point);

    if (!found.isValid() || model_->row(found.row()).reactions.isEmpty()) {
        return -1;
    }

    QStyleOptionViewItem option;
    initViewItemOption(&option);
    option.rect = visualRect(found);

    if (index != nullptr) {
        *index = found;
    }

    return delegate_->reaction_at(option, found, point);
}

bool MessageView::pins_link_under(QPoint point) const
{
    QModelIndex found = indexAt(point);

    if (!found.isValid() || model_->row(found.row()).kind != MessageRow::Kind::PIN) {
        return false;
    }

    QStyleOptionViewItem option;
    initViewItemOption(&option);
    option.rect = visualRect(found);

    return delegate_->pins_link_at(option, found, point);
}

bool MessageView::reply_under(QPoint point, QModelIndex* index) const
{
    QModelIndex found = indexAt(point);

    if (!found.isValid() || !model_->row(found.row()).reply) {
        return false;
    }

    QStyleOptionViewItem option;
    initViewItemOption(&option);
    option.rect = visualRect(found);

    if (index != nullptr) {
        *index = found;
    }

    return delegate_->reply_at(option, found, point);
}

} // namespace binguschat::ui
