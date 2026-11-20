// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include "debug_model.hpp"

#include <binguschat/core/core.hpp>

#include <QObject>
#include <QString>

#include <memory>
#include <vector>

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

    // Each returns the request ID, or 0 if the core refused the command (overloaded or shutting down).
    quint64 ping(const QString& text);

    // `issuer` is the ID server as the user typed it; the core normalizes it.
    quint64 sign_in(const QString& issuer, const QString& login, const QString& password);

    // What the core recorded after the record with ID `after` (core::Config::debug_capture).
    [[nodiscard]] std::vector<DebugRecord> debug_records(quint64 after) const;

signals:
    void pong(quint64 request, const QString& text, quint64 handled);

    // Always the first signal: whether an account was signed in when the client last ran.
    void restored(bool signed_in, const QString& username, const QString& display_name);

    void signed_in(quint64 request, const QString& username, const QString& display_name);

    // The ID server's current view of the account: at startup, then about once a day.
    void account_updated(const QString& username, const QString& display_name);

    // `message` is ready to show to the user.
    void sign_in_failed(quint64 request, const QString& message);

    // The ID session ended (revoked or expired); guild sessions stay until their own deadlines.
    void signed_out(const QString& message);

    // Events were lost while the UI was not draining; views must reload their state.
    void events_dropped(quint64 count);

private:
    void drain();

    std::unique_ptr<core::Core> core_;
};

} // namespace binguschat::ui
