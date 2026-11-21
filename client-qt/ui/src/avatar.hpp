// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include <QPixmap>
#include <QString>
#include <QWidget>

class QPainter;

namespace binguschat::ui {

// Pictures of people are rounded rectangles, like guild icons: the picture when there is one, else
// initials on a color taken from `key` (a member or account ID), so it never changes between runs.
// The picture should already be the rectangle's size (avatar_pixmap), so drawing does not scale it.
void paint_avatar(QPainter& painter, const QRectF& rect, const QPixmap& picture, const QString& name, const QString& key);

// An avatar file made `side` pixels square for a screen with `ratio` device pixels per pixel. Made
// smaller by averaging every pixel it covers (drawing a large picture small would sample only a
// few, which shimmers on patterns), once per size, then kept. Null for an empty path or a file Qt
// cannot read (WebP needs the qt6-imageformats plugin).
[[nodiscard]] QPixmap avatar_pixmap(const QString& path, int side, qreal ratio);

// Whether the file can be shown at all.
[[nodiscard]] bool avatar_readable(const QString& path);

// A fixed-size avatar.
class AvatarWidget : public QWidget {
    Q_OBJECT

public:
    explicit AvatarWidget(int size, QWidget* parent = nullptr);

    void set_avatar(const QString& file, const QString& name, const QString& key);

    // The picture being shown, if any (not the initials).
    [[nodiscard]] bool has_picture() const;

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    QString file_;
    QString name_;
    QString key_;
};

} // namespace binguschat::ui
