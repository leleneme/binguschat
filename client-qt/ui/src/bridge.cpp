// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "bridge.hpp"

#include <binguschat/core/overloaded.hpp>

#include <QMetaObject>

#include <utility>
#include <variant>

namespace binguschat::ui {

Bridge::Bridge(core::Config config, QObject* parent)
    : QObject { parent }
{
    // Called on a core thread: only queue a drain on this object's (the UI) thread.
    core_ = std::make_unique<core::Core>(config, [this] {
        QMetaObject::invokeMethod(this, &Bridge::drain, Qt::QueuedConnection);
    });
}

Bridge::~Bridge()
{
    // Stop the core's threads before this object goes away, so no wake can target it afterwards.
    core_.reset();
}

quint64 Bridge::ping(const QString& text)
{
    auto request = core_->next_request_id();

    if (!core_->submit(core::Ping { request, text.toStdString() })) {
        return 0;
    }

    return request.value;
}

void Bridge::drain()
{
    for (auto& event : core_->drain()) {
        std::visit(core::Overloaded {
                       [this](core::Pong& pong) {
                           emit this->pong(pong.request.value, QString::fromStdString(pong.text), pong.handled);
                       },
                       [this](core::EventsDropped& dropped) { emit events_dropped(dropped.count); },
                       // Sign-in and guild events have no UI yet.
                       [](auto&) { },
                   },
            event);
    }
}

} // namespace binguschat::ui
