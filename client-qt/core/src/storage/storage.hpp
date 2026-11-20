// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include "outbox.hpp"
#include "storage/store.hpp"

#include <memory>
#include <string>
#include <variant>

namespace binguschat::core::storage {

struct SaveIdSession {
    IdSessionRecord session;
};

struct SaveGuild {
    GuildRecord guild;
};

// Only the polling statistics of a guild already saved.
struct SavePollStats {
    std::string origin;
    detail::PollStats stats;
};

struct SavePending {
    PendingMessage message;
};

struct RemovePending {
    std::string client_message_id;
};

struct SaveDraftMessage {
    Draft draft;
};

struct ClearIdSession { };

struct RemoveGuild {
    std::string origin;
};

struct SaveSetting {
    std::string key;
    std::string value;
};

using StorageMessage = std::variant<SaveIdSession, SaveGuild, SavePollStats, SavePending, RemovePending, SaveDraftMessage, ClearIdSession,
    RemoveGuild, SaveSetting>;

// The storage thread's behavior: it owns the store and applies writes in the order they arrive.
// Writes still queued when it stops are applied rather than dropped. A failed write is reported to
// the UI as StorageFailed; the coordinator's in-memory state stays authoritative.
class Storage {
public:
    Storage(Store store, std::shared_ptr<detail::Outbox> outbox);

    void handle(StorageMessage&& message);
    void on_unhandled(StorageMessage&& message);

private:
    Store store_;
    std::shared_ptr<detail::Outbox> outbox_;
};

} // namespace binguschat::core::storage
