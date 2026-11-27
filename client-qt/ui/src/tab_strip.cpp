// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "tab_strip.hpp"

#include "emoji.hpp"
#include "emoji_image.hpp"
#include "guild_rail.hpp"
#include "guild_store.hpp"
#include "style.hpp"

#include <QApplication>
#include <QFontMetricsF>
#include <QMouseEvent>
#include <QPainter>
#include <QScrollBar>
#include <QStyleFactory>
#include <QTabBar>
#include <QTimer>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

namespace binguschat::ui {

QIcon guild_tab_icon(const GuildEntry* guild, qreal ratio, const QFont& font)
{
    if (guild == nullptr) {
        return { };
    }

    int pixels = static_cast<int>(std::lround(TAB_ICON * ratio));
    QPixmap pixmap { pixels, pixels };
    pixmap.setDevicePixelRatio(ratio);
    pixmap.fill(Qt::transparent);

    QString key = guild->state ? QString::fromStdString(guild->state->guild_id) : guild->origin;
    QPainter painter { &pixmap };
    painter.setOpacity(guild->state ? 1.0 : 0.45);
    paint_guild_icon(painter, QRectF { 0, 0, TAB_ICON, TAB_ICON }, GuildRail::color_for(key), GuildRail::initials(guild->name()), font);
    painter.end();

    return QIcon { pixmap };
}

TabStyle::TabStyle(QObject* parent)
    : QProxyStyle { QStyleFactory::create(QStringLiteral("Fusion")) }
{
    setParent(parent);
}

void TabStyle::drawItemText(QPainter* painter, const QRect& rect, int flags, const QPalette& palette, bool enabled, const QString& text,
    QPalette::ColorRole role) const
{
    bool bold = painter->font().weight() >= QFont::DemiBold;

    painter->save();

    if (bold) {
        painter->setFont(bold_font(painter->font()));
    }

    if (emoji::find_all(text).empty()) {
        QProxyStyle::drawItemText(painter, rect, flags, palette, enabled, text, role);
    } else {
        QFontMetricsF metrics { painter->font() };
        QString shown = emoji::elided_text(metrics, text, rect.width());
        qreal width = emoji::text_width(metrics, shown);

        qreal left = flags & Qt::AlignHCenter ? rect.center().x() - width / 2 : flags & Qt::AlignRight ? rect.right() - width : rect.left();
        qreal baseline = rect.center().y() - metrics.height() / 2 + metrics.ascent();

        painter->setPen(enabled ? palette.color(role) : palette.color(QPalette::Disabled, role));
        emoji::draw_text(*painter, QPointF { left, baseline }, shown);
    }

    painter->restore();
}

TabScroller::TabScroller(QTabBar* tabs, QWidget* parent)
    : QScrollArea { parent }
    , tabs_ { tabs }
{
    setObjectName("tab_scroll");
    setFrameShape(QFrame::NoFrame);
    setFocusPolicy(Qt::NoFocus);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setWidgetResizable(true);
    setWidget(tabs);
    viewport()->setAutoFillBackground(false);
    tabs->installEventFilter(this);

    bar_ = new QScrollBar { Qt::Horizontal, this };
    bar_->setObjectName("tab_scroll_bar");
    bar_->hide();

    QScrollBar* inner = horizontalScrollBar();

    connect(inner, &QScrollBar::rangeChanged, this, [this](int minimum, int maximum) {
        bar_->setRange(minimum, maximum);
        bar_->setPageStep(viewport()->width());
        bar_->setVisible(maximum > minimum);
    });

    connect(inner, &QScrollBar::valueChanged, bar_, &QScrollBar::setValue);
    connect(bar_, &QScrollBar::valueChanged, inner, &QScrollBar::setValue);
    connect(tabs, &QTabBar::currentChanged, this, &TabScroller::show_current);

    drag_timer_ = new QTimer { this };
    drag_timer_->setInterval(16);
    connect(drag_timer_, &QTimer::timeout, this, &TabScroller::drag_scroll);
}

QScrollBar* TabScroller::bar() const noexcept
{
    return bar_;
}

void TabScroller::resizeEvent(QResizeEvent* event)
{
    QScrollArea::resizeEvent(event);
    bar_->setGeometry(0, height() - BAR_HEIGHT, width(), BAR_HEIGHT);
    bar_->setPageStep(viewport()->width());
    bar_->raise();
    show_current();
}

bool TabScroller::eventFilter(QObject* watched, QEvent* event)
{
    if (watched != tabs_) {
        return QScrollArea::eventFilter(watched, event);
    }

    switch (event->type()) {
    case QEvent::Wheel: {
        auto* wheel = static_cast<QWheelEvent*>(event);
        QPoint delta = wheel->pixelDelta().isNull() ? wheel->angleDelta() / 4 : wheel->pixelDelta();
        QScrollBar* inner = horizontalScrollBar();
        inner->setValue(inner->value() - (delta.x() != 0 ? delta.x() : delta.y()));
        return true;
    }

    case QEvent::MouseButtonPress: {
        auto* mouse = static_cast<QMouseEvent*>(event);
        pressed_ = mouse->button() == Qt::LeftButton && tabs_->tabAt(mouse->position().toPoint()) >= 0;
        dragging_ = false;
        press_ = mouse->globalPosition();
        break;
    }

    case QEvent::MouseMove: {
        auto* mouse = static_cast<QMouseEvent*>(event);

        if (!pressed_ || !mouse->buttons().testFlag(Qt::LeftButton)) {
            break;
        }

        cursor_ = mouse->globalPosition();
        dragging_ = dragging_ || (cursor_ - press_).manhattanLength() >= QApplication::startDragDistance();

        if (dragging_ && drag_step() != 0) {
            drag_timer_->start();
        }

        break;
    }

    case QEvent::MouseButtonRelease:
        pressed_ = false;
        dragging_ = false;
        drag_timer_->stop();
        break;

    default:
        break;
    }

    return QScrollArea::eventFilter(watched, event);
}

// Pixels per tick: faster the closer the cursor is to an edge, fastest past it.
int TabScroller::drag_step() const
{
    qreal x = viewport()->mapFromGlobal(cursor_).x();
    qreal width = viewport()->width();
    qreal depth = x < DRAG_EDGE ? x - DRAG_EDGE : x > width - DRAG_EDGE ? x - (width - DRAG_EDGE) : 0;
    return static_cast<int>(std::clamp(depth / 3, -24.0, 24.0));
}

// The tab bar places the dragged tab from the cursor in its own coordinates, which change as
// it scrolls: it is told where the cursor now is.
void TabScroller::drag_scroll()
{
    int step = drag_step();

    if (!dragging_ || step == 0) {
        drag_timer_->stop();
        return;
    }

    QScrollBar* inner = horizontalScrollBar();
    inner->setValue(inner->value() + step);

    QMouseEvent move { QEvent::MouseMove, tabs_->mapFromGlobal(cursor_), cursor_, Qt::NoButton, Qt::LeftButton,
        QGuiApplication::keyboardModifiers() };
    QApplication::sendEvent(tabs_, &move);
}

// After the tabs are laid out again.
void TabScroller::show_current()
{
    QTimer::singleShot(0, this, [this] {
        if (QRect tab = tabs_->tabRect(tabs_->currentIndex()); tab.isValid()) {
            ensureVisible(tab.center().x(), tab.center().y(), tab.width() / 2 + 1, 0);
        }
    });
}

} // namespace binguschat::ui
