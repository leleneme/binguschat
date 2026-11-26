// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include <QFont>
#include <QIcon>
#include <QPointF>
#include <QProxyStyle>
#include <QScrollArea>

class QScrollBar;
class QTabBar;
class QTimer;

namespace binguschat::ui {

struct GuildEntry;

// On each tab, beside its title, like a page's icon in a browser.
inline constexpr int TAB_ICON = 22;

[[nodiscard]] QIcon guild_tab_icon(const GuildEntry* guild, qreal ratio, const QFont& font);

// Under the style sheet, which cannot set the font's weight axis: its semibold (the current
// tab's label) drawn with the axis set too.
class TabStyle : public QProxyStyle {
public:
    explicit TabStyle(QObject* parent);

    void drawItemText(QPainter* painter, const QRect& rect, int flags, const QPalette& palette, bool enabled, const QString& text,
        QPalette::ColorRole role) const override;
};

// The tabs, scrolled sideways once they no longer fit, with a thin bar over their bottom edge. The
// wheel scrolls them, the current one is kept in view, and a tab dragged to either edge scrolls
// them along.
class TabScroller : public QScrollArea {
public:
    TabScroller(QTabBar* tabs, QWidget* parent);

    [[nodiscard]] QScrollBar* bar() const noexcept;

protected:
    void resizeEvent(QResizeEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    static constexpr int BAR_HEIGHT = 4;
    static constexpr qreal DRAG_EDGE = 32;

    [[nodiscard]] int drag_step() const;
    void drag_scroll();
    void show_current();

    QTabBar* tabs_;
    QScrollBar* bar_ = nullptr;

    QTimer* drag_timer_ = nullptr;
    bool pressed_ = false;
    bool dragging_ = false;
    QPointF press_;
    QPointF cursor_;
};

} // namespace binguschat::ui
