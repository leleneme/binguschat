// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "binguschat/core/actor.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>

using namespace binguschat::core;
using namespace std::chrono_literals;

namespace {

// Results shared with the test thread; the behaviors themselves stay on their actor's thread.
struct Observed {
    std::mutex mutex;
    std::vector<int> values;
    std::thread::id thread;
    std::atomic<int> deadlines = 0;
    std::atomic<bool> stopped = false;
};

struct Recorder {
    std::shared_ptr<Observed> observed;

    void handle(int&& value)
    {
        std::scoped_lock lock { observed->mutex };
        observed->values.push_back(value);
        observed->thread = std::this_thread::get_id();
    }

    void on_stop()
    {
        observed->stopped = true;
    }
};

// Fires a timer every 10 ms without receiving any message.
struct Ticker {
    std::shared_ptr<Observed> observed;
    Deadline next = Clock::now() + 10ms;

    void handle(int&&) { }

    [[nodiscard]] std::optional<Deadline> next_deadline() const
    {
        return next;
    }

    void on_deadline(Deadline now)
    {
        ++observed->deadlines;
        next = now + 10ms;
    }
};

bool wait_for(auto condition)
{
    for (auto deadline = Clock::now() + 5s; Clock::now() < deadline; std::this_thread::sleep_for(1ms)) {
        if (condition()) {
            return true;
        }
    }

    return false;
}

} // namespace

TEST_CASE("an actor handles its messages in order on its own thread")
{
    auto observed = std::make_shared<Observed>();
    Actor<int, Recorder> actor { "recorder", 16, Recorder { observed } };

    for (int value = 1; value <= 5; ++value) {
        REQUIRE(actor.address().send(int { value }));
    }

    REQUIRE(wait_for([&] {
        std::scoped_lock lock { observed->mutex };
        return observed->values.size() == 5;
    }));

    std::scoped_lock lock { observed->mutex };
    CHECK(observed->values == std::vector { 1, 2, 3, 4, 5 });
    CHECK(observed->thread != std::this_thread::get_id());
}

TEST_CASE("addresses can send from many threads at once")
{
    auto observed = std::make_shared<Observed>();
    Actor<int, Recorder> actor { "recorder", 1024, Recorder { observed } };

    {
        std::vector<std::jthread> senders;

        for (int sender = 0; sender < 4; ++sender) {
            senders.emplace_back([address = actor.address()] {
                for (int value = 0; value < 100; ++value) {
                    REQUIRE(address.send_until(int { value }, Clock::now() + 5s));
                }
            });
        }
    }

    CHECK(wait_for([&] {
        std::scoped_lock lock { observed->mutex };
        return observed->values.size() == 400;
    }));
}

TEST_CASE("deadlines fire without any message")
{
    auto observed = std::make_shared<Observed>();
    Actor<int, Ticker> actor { "ticker", 4, Ticker { observed } };

    CHECK(wait_for([&] { return observed->deadlines >= 3; }));
}

TEST_CASE("stopping runs on_stop, joins, and makes sends fail")
{
    auto observed = std::make_shared<Observed>();
    Actor<int, Recorder> actor { "recorder", 4, Recorder { observed } };
    auto address = actor.address();

    actor.stop(1s);
    CHECK(observed->stopped);
    CHECK(address.send(1).error() == QueueError::CLOSED);

    // Stopping again, and destroying afterwards, are no-ops.
    actor.stop(1s);
}

namespace {

// An event source besides the inbox, standing in for a socket poll.
struct Source {
    std::mutex mutex;
    std::condition_variable changed;
    bool woken = false;
    std::vector<int> events;
    std::vector<int> seen;
};

struct Poller {
    std::shared_ptr<Source> source;

    void handle(int&& value)
    {
        std::scoped_lock lock { source->mutex };
        source->seen.push_back(value);
    }

    void wait_until(Deadline deadline)
    {
        std::unique_lock lock { source->mutex };
        source->changed.wait_until(lock, deadline, [this] { return source->woken || !source->events.empty(); });
        source->woken = false;

        for (int event : source->events) {
            source->seen.push_back(-event);
        }

        source->events.clear();
    }

    void wake() noexcept
    {
        std::scoped_lock lock { source->mutex };
        source->woken = true;
        source->changed.notify_one();
    }
};

bool wait_for_seen(Source& source, std::size_t count, std::chrono::milliseconds timeout)
{
    auto deadline = Clock::now() + timeout;

    while (Clock::now() < deadline) {
        {
            std::scoped_lock lock { source.mutex };

            if (source.seen.size() >= count) {
                return true;
            }
        }

        std::this_thread::sleep_for(1ms);
    }

    return false;
}

} // namespace

TEST_CASE("a behavior with its own wait is woken by sends instead of idling")
{
    auto source = std::make_shared<Source>();
    Actor<int, Poller> actor { "poller", 16, Poller { source } };

    // Well under IDLE_WAIT: only wake() can explain a delivery this fast.
    for (int value = 1; value <= 3; ++value) {
        auto sent_at = Clock::now();
        REQUIRE(actor.address().send(int { value }));
        REQUIRE(wait_for_seen(*source, static_cast<std::size_t>(value), 500ms));
        CHECK(Clock::now() - sent_at < Actor<int, Poller>::IDLE_WAIT / 2);
    }
}

TEST_CASE("a behavior with its own wait handles both of its sources")
{
    auto source = std::make_shared<Source>();
    Actor<int, Poller> actor { "poller", 16, Poller { source } };

    {
        std::scoped_lock lock { source->mutex };
        source->events.push_back(7);
        source->changed.notify_one();
    }

    REQUIRE(actor.address().send(1));
    REQUIRE(wait_for_seen(*source, 2, 500ms));

    std::scoped_lock lock { source->mutex };
    CHECK(std::ranges::find(source->seen, -7) != source->seen.end());
    CHECK(std::ranges::find(source->seen, 1) != source->seen.end());
}

TEST_CASE("stopping wakes a behavior that is waiting on its own source")
{
    auto source = std::make_shared<Source>();
    Actor<int, Poller> actor { "poller", 16, Poller { source } };
    auto address = actor.address();

    auto started = Clock::now();
    actor.stop(1000ms);

    CHECK(Clock::now() - started < 500ms);
    CHECK(address.send(1).error() == QueueError::CLOSED);
}

namespace {

struct Slow {
    std::shared_ptr<Observed> observed;

    void handle(int&& value)
    {
        std::this_thread::sleep_for(50ms);
        std::scoped_lock lock { observed->mutex };
        observed->values.push_back(value);
    }

    void on_unhandled(int&& value)
    {
        std::scoped_lock lock { observed->mutex };
        observed->values.push_back(-value);
    }
};

} // namespace

TEST_CASE("messages still queued at stop go to on_unhandled")
{
    auto observed = std::make_shared<Observed>();

    {
        Actor<int, Slow> actor { "slow", 16, Slow { observed } };

        for (int value = 1; value <= 5; ++value) {
            REQUIRE(actor.address().send(int { value }));
        }

        std::this_thread::sleep_for(20ms);
    }

    // Every message was either handled or reported as unhandled, exactly once.
    std::scoped_lock lock { observed->mutex };
    REQUIRE(observed->values.size() == 5);

    std::vector<int> magnitudes;

    for (int value : observed->values) {
        magnitudes.push_back(value < 0 ? -value : value);
    }

    std::ranges::sort(magnitudes);
    CHECK(magnitudes == std::vector { 1, 2, 3, 4, 5 });
    CHECK(observed->values.front() == 1);
}

namespace {

// Sends itself a follow-up through the address it gets at start.
struct Echoer {
    std::shared_ptr<Observed> observed;
    std::optional<Address<int>> self;

    void on_start(Address<int> address)
    {
        self = std::move(address);
    }

    void handle(int&& value)
    {
        {
            std::scoped_lock lock { observed->mutex };
            observed->values.push_back(value);
        }

        if (value > 0) {
            static_cast<void>(self->send(-value));
        }
    }
};

} // namespace

TEST_CASE("on_start gives the behavior its own address")
{
    auto observed = std::make_shared<Observed>();
    Actor<int, Echoer> actor { "echoer", 16, Echoer { observed, std::nullopt } };

    REQUIRE(actor.address().send(4));

    auto deadline = Clock::now() + 1s;

    while (Clock::now() < deadline) {
        {
            std::scoped_lock lock { observed->mutex };

            if (observed->values.size() == 2) {
                break;
            }
        }

        std::this_thread::sleep_for(1ms);
    }

    std::scoped_lock lock { observed->mutex };
    CHECK(observed->values == std::vector { 4, -4 });
}
