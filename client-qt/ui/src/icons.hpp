// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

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

    // The icon's side in pixels; the button grows to fit it.
    void set_icon_side(int side);

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    QString icon_;
    int icon_side_;
};

} // namespace binguschat::ui
