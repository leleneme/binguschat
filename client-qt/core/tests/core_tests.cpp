// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "binguschat/core/core.hpp"

#include <doctest/doctest.h>

#include <atomic>
#include <chrono>
#include <optional>
#include <string>
#include <thread>
#include <variant>
#include <vector>

using namespace binguschat::core;
using namespace std::chrono_literals;

namespace {

// Stands in for the UI: counts wakes and drains like a UI thread would.
struct FakeUi {
    std::atomic<int> wakes = 0;

    std::vector<Event> wait_for_events(Core& core, std::size_t count)
    {
        std::vector<Event> events;

        for (auto deadline = std::chrono::steady_clock::now() + 5s; std::chrono::steady_clock::now() < deadline;) {
            for (auto& event : core.drain()) {
                events.push_back(std::move(event));
            }

            if (events.size() >= count) {
                break;
            }

            std::this_thread::sleep_for(1ms);
        }

        return events;
    }
};

} // namespace

TEST_CASE("a command reaches the coordinator and its event comes back through drain")
{
    FakeUi ui;
    Core core { Config { }, [&] { ++ui.wakes; } };

    auto request = core.next_request_id();
    REQUIRE(core.submit(Ping { request, "hello" }));

    // Restored always comes first.
    auto events = ui.wait_for_events(core, 2);
    REQUIRE(events.size() == 2);
    CHECK(std::holds_alternative<Restored>(events[0]));

    auto* pong = std::get_if<Pong>(&events[1]);
    REQUIRE(pong != nullptr);
    CHECK(pong->request == request);
    CHECK(pong->text == "hello");
    CHECK(pong->handled == 1);
    CHECK(ui.wakes >= 1);
}

TEST_CASE("request IDs are unique")
{
    Core core { Config { }, [] { } };
    CHECK(core.next_request_id() != core.next_request_id());
}

TEST_CASE("wakes are coalesced until the UI drains")
{
    FakeUi ui;
    Core core { Config { }, [&] { ++ui.wakes; } };

    for (int index = 0; index < 10; ++index) {
        REQUIRE(core.submit(Ping { core.next_request_id(), "x" }));
    }

    // Give the coordinator time to publish everything before the first drain. The one wake came
    // with Restored, at construction.
    std::this_thread::sleep_for(50ms);
    CHECK(ui.wakes == 1);
    CHECK(ui.wait_for_events(core, 11).size() == 11);

    REQUIRE(core.submit(Ping { core.next_request_id(), "again" }));
    CHECK(ui.wait_for_events(core, 1).size() == 1);
    CHECK(ui.wakes == 2);
}

TEST_CASE("an overflowing outbox drops events and says so")
{
    Core core { Config { .inbox_capacity = 64, .outbox_capacity = 2, .allow_loopback_http = false, .database_path = std::nullopt, .cache_directory = std::nullopt, .wall_clock = { } },
        [] { } };

    for (int index = 0; index < 5; ++index) {
        REQUIRE(core.submit(Ping { core.next_request_id(), "x" }));
    }

    std::this_thread::sleep_for(50ms);
    auto events = core.drain();

    REQUIRE(events.size() == 3);
    CHECK(std::holds_alternative<Restored>(events[0]));
    CHECK(std::holds_alternative<Pong>(events[1]));
    REQUIRE(std::holds_alternative<EventsDropped>(events[2]));
    CHECK(std::get<EventsDropped>(events[2]).count == 4);
}
