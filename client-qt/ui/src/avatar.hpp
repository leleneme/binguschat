// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include <QHash>
#include <QObject>
#include <QPixmap>
#include <QRectF>
#include <QSet>
#include <QString>

class QImage;
class QPainter;
class QQuickPaintedItem;

namespace binguschat::ui {

class Bridge;

// Members' avatar files, by URL, and guilds' pictures and custom emoji images, by hash. Views ask
// while they paint, so only those on screen are fetched; each picture is asked for once per run (a failed one shows initials
// until the next run).
class AvatarStore : public QObject {
    Q_OBJECT

public:
    explicit AvatarStore(Bridge& bridge, QObject* parent = nullptr);

    // The file when it is on this device; otherwise empty, and it is fetched: `changed` says when.
    [[nodiscard]] QString file(const QString& issuer, const QString& url);

    // A guild's picture, by the hash its state names, the same way: empty until it is on this device,
    // and `guild_changed` says when it is.
    [[nodiscard]] QString guild_file(const QString& origin, const QString& hash);

    // A custom emoji's image, by the hash its state names, the same way; `emoji_changed` says when.
    [[nodiscard]] QString emoji_file(const QString& origin, const QString& hash);

signals:
    void changed(const QString& url);
    void guild_changed(const QString& origin);
    void emoji_changed(const QString& origin);

private:
    Bridge& bridge_;
    QHash<QString, QString> files_;
    QSet<QString> asked_;

    QHash<QString, QString> guild_files_;
    QSet<QString> guild_asked_;

    QHash<QString, QString> emoji_files_;
    QSet<QString> emoji_asked_;
};

// Pictures of people are rounded rectangles, like guild icons: the picture when there is one, else
// initials on a color taken from `key` (a member or account ID), so it never changes between runs.
// The picture should already be the rectangle's size (avatar_pixmap), so drawing does not scale it.
void paint_avatar(QPainter& painter, const QRectF& rect, const QPixmap& picture, const QString& name, const QString& key);

// An avatar file made `side` pixels square for a screen with `ratio` device pixels per pixel, cached
// per size. Null for an empty path or a file Qt cannot read (WebP needs the qt6-imageformats plugin).
[[nodiscard]] QPixmap avatar_pixmap(const QString& path, int side, qreal ratio);

[[nodiscard]] bool avatar_readable(const QString& path);

// An image drawn whole, centered in a square of `pixels` pixels.
[[nodiscard]] QPixmap emoji_square(const QImage& image, int pixels, qreal ratio);

// A custom emoji's image file drawn whole, centered in a square of `size` pixels for a screen with
// `ratio` device pixels per pixel, cached per size. Null for a file Qt cannot read. An animated file
// gives the frame showing now, when a `viewer` (the item painting, with the `area` of it that shows
// the emoji) is given: it is updated as the frames change (EmojiAnimator); otherwise the first frame.
[[nodiscard]] QPixmap emoji_pixmap(const QString& file, int size, qreal ratio, QQuickPaintedItem* viewer = nullptr, const QRectF& area = { });

} // namespace binguschat::ui
