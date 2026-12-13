// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "avatar.hpp"
#include "style.hpp"

#include "bridge.hpp"
#include "emoji_animator.hpp"
#include "emoji_image.hpp"
#include "guild_rail.hpp"

#include <QCache>
#include <QFile>
#include <QImageReader>
#include <QPainter>
#include <QPainterPath>
#include <QPixmapCache>
#include <QSet>

#include <algorithm>
#include <cmath>

namespace binguschat::ui {

void paint_avatar(QPainter& painter, const QRectF& rect, const QPixmap& picture, const QString& name, const QString& key)
{
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);

    double radius = rect.width() * 0.25;

    if (!picture.isNull()) {
        QPainterPath shape;
        shape.addRoundedRect(rect, radius, radius);
        painter.setClipPath(shape);
        painter.drawPixmap(rect, picture, picture.rect());
        painter.restore();
        return;
    }

    QColor fill = GuildRailModel::color_for(key);
    QLinearGradient gradient { rect.topLeft(), rect.bottomLeft() };
    gradient.setColorAt(0, fill.lighter(110));
    gradient.setColorAt(1, fill.darker(108));
    painter.setPen(QPen { QColor { 0, 0, 0, 30 }, 1 });
    painter.setBrush(gradient);
    painter.drawRoundedRect(rect.adjusted(0.5, 0.5, -0.5, -0.5), radius, radius);

    QFont letters = painter.font();
    letters = bold_font(letters);
    letters.setPixelSize(std::max(8, static_cast<int>(rect.height() * 0.4)));
    painter.setFont(letters);
    painter.setPen(Qt::white);
    emoji::draw_text_centered(painter, rect, GuildRailModel::initials(name));
    painter.restore();
}

namespace {

    // Avatars are shown at most a little over 100 points wide, so twice that at 4x is plenty; a huge
    // file is decoded straight to this size.
    constexpr int SOURCE_SIDE = 512;

    constexpr qsizetype SOURCE_CACHE_BYTES = 16 * 1024 * 1024;

    QImage source(const QString& path)
    {
        static QCache<QString, QImage> sources { SOURCE_CACHE_BYTES };

        // Files that are there but cannot be decoded, so they are not read again on every paint.
        static QSet<QString> broken;

        if (const QImage* found = sources.object(path)) {
            return *found;
        }

        if (broken.contains(path)) {
            return { };
        }

        QImageReader reader { path };

        if (QSize size = reader.size(); size.width() > SOURCE_SIDE || size.height() > SOURCE_SIDE) {
            reader.setScaledSize(size.scaled(SOURCE_SIDE, SOURCE_SIDE, Qt::KeepAspectRatio));
        }

        QImage image = reader.read();

        if (image.isNull()) {
            if (QFile::exists(path)) {
                broken.insert(path);
            }

            return { };
        }

        // Averaging needs premultiplied alpha, or transparent pixels bleed their color into edges.
        image.convertTo(QImage::Format_ARGB32_Premultiplied);
        sources.insert(path, new QImage { image }, image.sizeInBytes());
        return image;
    }

} // namespace

QPixmap avatar_pixmap(const QString& path, int side, qreal ratio)
{
    if (path.isEmpty() || side <= 0) {
        return { };
    }

    int pixels = std::max(1, static_cast<int>(std::lround(side * ratio)));
    QString key = QStringLiteral("avatar:%1:%2").arg(pixels).arg(path);
    QPixmap picture;

    // Avatar files never change: each picture has its own name.
    if (QPixmapCache::find(key, &picture)) {
        return picture;
    }

    QImage image = source(path);

    if (image.isNull()) {
        return { };
    }

    // Qt's smooth scaling averages the area each new pixel covers when making a picture smaller.
    if (image.width() != pixels || image.height() != pixels) {
        image = image.scaled(pixels, pixels, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    }

    picture = QPixmap::fromImage(std::move(image));
    picture.setDevicePixelRatio(ratio);
    QPixmapCache::insert(key, picture);
    return picture;
}

bool avatar_readable(const QString& path)
{
    return !path.isEmpty() && !source(path).isNull();
}

AvatarStore::AvatarStore(Bridge& bridge, QObject* parent)
    : QObject { parent }
    , bridge_ { bridge }
{
    connect(&bridge_, &Bridge::avatar_ready, this, [this](const QString& url, const QString& path) {
        files_.insert(url, path);
        emit changed(url);
    });

    connect(&bridge_, &Bridge::guild_icon_ready, this, [this](const QString& origin, const QString& hash, const QString& path) {
        guild_files_.insert(origin + u'/' + hash, path);
        emit guild_changed(origin);
    });

    connect(&bridge_, &Bridge::guild_emoji_ready, this, [this](const QString& origin, const QString& hash, const QString& path) {
        emoji_files_.insert(origin + u'/' + hash, path);
        emit emoji_changed(origin);
    });

    // Signing out deletes the downloaded pictures with the rest of the account's files.
    connect(&bridge_, &Bridge::signed_out, this, [this](const QString&, bool requested) {
        if (requested) {
            files_.clear();
            asked_.clear();
            guild_files_.clear();
            guild_asked_.clear();
            emoji_files_.clear();
            emoji_asked_.clear();
        }
    });
}

QString AvatarStore::file(const QString& issuer, const QString& url)
{
    if (url.isEmpty()) {
        return { };
    }

    if (auto found = files_.constFind(url); found != files_.constEnd()) {
        return *found;
    }

    if (asked_.contains(url)) {
        return { };
    }

    // An earlier run may have it already.
    if (QString cached = bridge_.cached_avatar(issuer, url); !cached.isEmpty()) {
        files_.insert(url, cached);
        return cached;
    }

    // A busy core is asked again on the next paint.
    if (bridge_.fetch_avatar(issuer, url) != 0) {
        asked_.insert(url);
    }

    return { };
}

QString AvatarStore::guild_file(const QString& origin, const QString& hash)
{
    if (hash.isEmpty()) {
        return { };
    }

    QString key = origin + u'/' + hash;

    if (auto found = guild_files_.constFind(key); found != guild_files_.constEnd()) {
        return *found;
    }

    if (guild_asked_.contains(key)) {
        return { };
    }

    if (QString cached = bridge_.cached_guild_icon(origin, hash); !cached.isEmpty()) {
        guild_files_.insert(key, cached);
        return cached;
    }

    // A busy core is asked again on the next paint.
    if (bridge_.fetch_guild_icon(origin, hash) != 0) {
        guild_asked_.insert(key);
    }

    return { };
}

QString AvatarStore::emoji_file(const QString& origin, const QString& hash)
{
    if (hash.isEmpty()) {
        return { };
    }

    QString key = origin + u'/' + hash;

    if (auto found = emoji_files_.constFind(key); found != emoji_files_.constEnd()) {
        return *found;
    }

    if (emoji_asked_.contains(key)) {
        return { };
    }

    if (QString cached = bridge_.cached_guild_emoji(origin, hash); !cached.isEmpty()) {
        emoji_files_.insert(key, cached);
        return cached;
    }

    // A busy core is asked again on the next paint.
    if (bridge_.fetch_guild_emoji(origin, hash) != 0) {
        emoji_asked_.insert(key);
    }

    return { };
}

QPixmap emoji_square(const QImage& image, int pixels, qreal ratio)
{
    // Centered in a square, as large as it fits.
    QImage scaled = image.scaled(pixels, pixels, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    QImage square { pixels, pixels, QImage::Format_ARGB32_Premultiplied };
    square.fill(Qt::transparent);

    QPainter painter { &square };
    painter.drawImage((pixels - scaled.width()) / 2, (pixels - scaled.height()) / 2, scaled);
    painter.end();

    QPixmap pixmap = QPixmap::fromImage(std::move(square));
    pixmap.setDevicePixelRatio(ratio);
    return pixmap;
}

QPixmap emoji_pixmap(const QString& file, int size, qreal ratio, QQuickPaintedItem* viewer, const QRectF& area)
{
    if (viewer != nullptr) {
        if (QPixmap frame = EmojiAnimator::instance().frame(file, size, ratio, viewer, area); !frame.isNull()) {
            return frame;
        }
    }

    int pixels = std::max(1, static_cast<int>(std::lround(size * ratio)));
    QString key = QStringLiteral("custom-emoji/%1/%2").arg(file).arg(pixels);
    QPixmap pixmap;

    if (!QPixmapCache::find(key, &pixmap)) {
        QImage image { file };

        if (image.isNull()) {
            return { };
        }

        pixmap = emoji_square(image, pixels, ratio);
        QPixmapCache::insert(key, pixmap);
    }

    return pixmap;
}

} // namespace binguschat::ui
