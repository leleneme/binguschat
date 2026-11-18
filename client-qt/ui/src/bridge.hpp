// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include <binguschat/core/core.hpp>

#include <QObject>
#include <QString>

#include <memory>

namespace binguschat::ui {

// The only place the UI touches the core (client spec §5). It submits commands, and when the core
// wakes it, drains events on the UI thread and turns them into Qt signals. Core types stay on this
// side of the bridge; widgets only see Qt types.
class Bridge : public QObject {
    Q_OBJECT

public:
    explicit Bridge(core::Config config = { }, QObject* parent = nullptr);
    ~Bridge() override;

    Bridge(const Bridge&) = delete;
    Bridge& operator=(const Bridge&) = delete;
    Bridge(Bridge&&) = delete;
    Bridge& operator=(Bridge&&) = delete;

    // Returns the request ID, or 0 if the core refused the command (overloaded or shutting down).
    quint64 ping(const QString& text);

signals:
    void pong(quint64 request, const QString& text, quint64 handled);

    // Events were lost while the UI was not draining; views must reload their state.
    void events_dropped(quint64 count);

private:
    void drain();

    std::unique_ptr<core::Core> core_;
};

} // namespace binguschat::ui
