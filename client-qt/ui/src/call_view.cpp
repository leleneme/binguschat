// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "call_view.hpp"

#include "call_scene.hpp"
#include "quick.hpp"
#include "style.hpp"

#include <QEvent>
#include <QQuickWidget>
#include <QVBoxLayout>

namespace binguschat::ui {

CallView::CallView(Bridge& bridge, GuildStore& store, VoiceStore& voice, AvatarStore& avatars, quint64 view, QWidget* parent)
    : QWidget { parent }
    , scene_ { new CallScene { bridge, store, voice, avatars, view, *this } }
    , quick_ { new QQuickWidget { &quick_engine(), this } }
{
    setObjectName("call_view");

    quick_->setResizeMode(QQuickWidget::SizeRootObjectToView);
    quick_->setClearColor(theme_tokens().content);
    quick_->setInitialProperties({ { QStringLiteral("scene"), QVariant::fromValue(scene_) } });
    quick_->loadFromModule(QStringLiteral("Binguschat"), QStringLiteral("CallStage"));

    for (const QQmlError& error : quick_->errors()) {
        qWarning("%s", qPrintable(error.toString()));
    }

    auto* layout = new QVBoxLayout { this };
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(quick_);
}

CallView::~CallView()
{
    // The scene's items let go of their videos before the scene goes.
    delete quick_;
    delete scene_;
}

void CallView::show_channel(const QString& origin, const QString& channel_id)
{
    scene_->show_channel(origin, channel_id);
}

void CallView::refresh()
{
    scene_->refresh();
}

bool CallView::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == filtered_window_ && event->type() == QEvent::WindowStateChange) {
        update_on_screen();
    }

    return QWidget::eventFilter(watched, event);
}

void CallView::showEvent(QShowEvent* event)
{
    QWidget::showEvent(event);

    // Minimizing the window leaves the view visible, but nobody sees it.
    if (filtered_window_ != window()) {
        if (filtered_window_ != nullptr) {
            filtered_window_->removeEventFilter(this);
        }

        filtered_window_ = window();
        filtered_window_->installEventFilter(this);
    }

    update_on_screen();
}

void CallView::hideEvent(QHideEvent* event)
{
    QWidget::hideEvent(event);
    update_on_screen();
}

void CallView::update_on_screen()
{
    scene_->set_on_screen(isVisible() && !window()->isMinimized());
}

} // namespace binguschat::ui
