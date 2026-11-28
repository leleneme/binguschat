// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include <QIcon>
#include <QToolButton>

namespace binguschat::ui {

// One of the bundled Feather icons, by its Feather name, drawn in `color`.
[[nodiscard]] QPixmap feather_pixmap(const QString& name, int side, const QColor& color, qreal ratio);
[[nodiscard]] QIcon feather_icon(const QString& name, int side, const QColor& color, qreal ratio);

// A tool button showing a Feather icon in the palette's colors: muted, then the text color on hover
// or while checked.
class IconButton : public QToolButton {
    Q_OBJECT

public:
    explicit IconButton(const QString& icon, QWidget* parent = nullptr);

    [[nodiscard]] QSize sizeHint() const override;

    // Another icon, by its Feather name.
    void set_icon(const QString& icon);

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    QString icon_;
};

} // namespace binguschat::ui
