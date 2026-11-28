// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include "cache.hpp"
#include "debug_log.hpp"
#include "outbox.hpp"
#include "storage/store.hpp"

#include <filesystem>
#include <memory>
#include <optional>
#include <functional>
#include <string>
#include <vector>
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

// The state is immutable, so it is shared with the UI rather than copied.
struct SaveGuildState {
    std::shared_ptr<const GuildState> state;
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

struct CacheMessages {
    std::string origin;
    std::vector<Message> messages;
};

// What the cache holds for a channel: its newest messages, oldest first, and whether older ones
// are cached too.
struct CachedChannel {
    std::vector<Message> messages;
    bool has_more = false;
};

// Reads a channel from the cache; `reply` runs on the storage thread and must only hand the result
// off. It is not called if the read fails or storage stops first.
struct LoadCachedChannel {
    std::string origin;
    std::string channel_id;
    int limit = 50;
    std::move_only_function<void(CachedChannel)> reply;
};

struct ClearIdSession { };

// Signing out: the ID session and everything this account had on the device (guild sessions and
// states, cached history, unsent messages, drafts, and the downloaded attachments and avatars under
// `cache_directory`). Settings stay.
struct ForgetAccount {
    std::optional<std::filesystem::path> cache_directory;
};

// A guild forgotten on this device: its session, state and cached history, and its downloaded
// attachments under `cache_directory`.
struct RemoveGuild {
    std::string origin;
};

// Removes cached attachments and avatars that went unused for too long, and the least recently
// used ones while the cache is over its limit. `keep` is a file to leave alone (the account's avatar).
struct SweepCache {
    std::optional<std::filesystem::path> keep;
};

// Startup clean-up: downloads a crash left unfinished and old pasted pictures.
struct CleanCache { };

struct SaveSetting {
    std::string key;
    std::string value;
};

using StorageMessage = std::variant<SaveIdSession, SaveGuild, SavePollStats, SaveGuildState, SavePending, RemovePending, SaveDraftMessage, CacheMessages,
    LoadCachedChannel, ClearIdSession, ForgetAccount, RemoveGuild, SweepCache, CleanCache, SaveSetting>;

// The storage thread's behavior: it owns the store and applies writes in the order they arrive.
// Writes still queued when it stops are applied rather than dropped. A failed write is reported to
// the UI as StorageFailed; the coordinator's in-memory state stays authoritative.
class Storage {
public:
    Storage(Store store, std::shared_ptr<detail::Outbox> outbox, std::optional<std::filesystem::path> cache_directory = std::nullopt,
        std::shared_ptr<detail::DebugLog> debug = nullptr);

    void handle(StorageMessage&& message);
    void on_unhandled(StorageMessage&& message);

private:
    void sweep_cache(const SweepCache& sweep);
    void clean_cache();
    void report(const detail::SweepResult& removed);

    Store store_;
    std::shared_ptr<detail::Outbox> outbox_;
    std::optional<std::filesystem::path> cache_directory_;
    std::shared_ptr<detail::DebugLog> debug_;
};

} // namespace binguschat::core::storage
