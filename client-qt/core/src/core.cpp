// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "binguschat/core/core.hpp"
#include "binguschat/core/actor.hpp"
#include "coordinator.hpp"
#include "net/http_client.hpp"
#include "outbox.hpp"
#include "storage/storage.hpp"
#include "storage/store.hpp"

#include "binguschat/core/fatal.hpp"

#include <format>
#include <optional>
#include <string>

#include <atomic>
#include <utility>

namespace binguschat::core {

namespace {

    // What the database held at startup, and the store that now owns it.
    struct Opened {
        storage::Store store;
        storage::StoredState state;
        std::optional<std::string> failure;
    };

    // Opening happens before any thread starts, so the first command already sees restored state.
    // A database that cannot be opened is replaced by an empty in-memory one, and reported.
    Opened open_store(const Config& config)
    {
        auto fallback = [](std::string failure) {
            auto memory = storage::Store::open_in_memory();

            if (!memory) {
                fatal(std::format("cannot open even an in-memory database: {}", memory.error().message));
            }

            return Opened { std::move(*memory), { }, std::move(failure) };
        };

        if (!config.database_path) {
            return fallback("");
        }

        auto store = storage::Store::open(*config.database_path);

        if (!store) {
            return fallback(std::format("cannot open {}: {}", config.database_path->string(), store.error().message));
        }

        auto state = store->load();

        if (!state) {
            return fallback(std::format("cannot read {}: {}", config.database_path->string(), state.error().message));
        }

        return Opened { std::move(*store), std::move(*state), std::nullopt };
    }

    Restored restored_event(const storage::StoredState& state)
    {
        Restored restored;
        restored.settings = state.settings;

        if (state.id_session) {
            restored.account = state.id_session->account;
        }

        for (const auto& record : state.guilds) {
            restored.guilds.push_back(record.guild);

            if (record.state) {
                restored.states.push_back(record.state);
            }
        }

        restored.pending = state.pending;
        restored.drafts = state.drafts;
        return restored;
    }

} // namespace

struct Core::Impl {
    Impl(Config config, std::function<void()> wake)
        : Impl { config, std::move(wake), open_store(config) }
    {
    }

    Impl(const Config& config, std::function<void()> wake, Opened opened)
        : outbox { std::make_shared<detail::Outbox>(config.outbox_capacity, std::move(wake)) }
        , storage { "storage", config.inbox_capacity, storage::Storage { std::move(opened.store), outbox } }
        , coordinator { "coordinator", config.inbox_capacity,
            detail::Coordinator { outbox, http, net::OriginPolicy { .allow_loopback_http = config.allow_loopback_http },
                storage.address(), opened.state, config.wall_clock, config.cache_directory } }
    {
        // No command can arrive before the constructor returns, so Restored is always first.
        outbox->push(restored_event(opened.state));

        if (opened.failure && !opened.failure->empty()) {
            outbox->push(StorageFailed { *opened.failure });
        }
    }

    std::shared_ptr<detail::Outbox> outbox;
    std::atomic<std::uint64_t> next_request { 1 };

    // Before the coordinator, so it outlives the coordinator that starts requests on it.
    net::HttpClient http;

    // Before the coordinator: it stops after it, applying every write still queued.
    Actor<storage::StorageMessage, storage::Storage> storage;

    // Declared last, so it stops (and joins) first, before everything it uses is released.
    Actor<detail::CoordinatorMessage, detail::Coordinator> coordinator;
};

Core::Core(Config config, std::function<void()> wake)
    : impl_ { std::make_unique<Impl>(config, std::move(wake)) }
{
}

Core::~Core() = default;

std::expected<void, QueueError> Core::submit(Command command)
{
    return impl_->coordinator.address().send(detail::CoordinatorMessage { std::move(command) });
}

std::vector<Event> Core::drain()
{
    return impl_->outbox->drain();
}

RequestId Core::next_request_id() noexcept
{
    return RequestId { impl_->next_request.fetch_add(1, std::memory_order_relaxed) };
}

} // namespace binguschat::core
