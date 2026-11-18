// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "binguschat/core/queue.hpp"

#include <doctest/doctest.h>

#include <atomic>
#include <chrono>
#include <memory>
#include <thread>
#include <vector>

using namespace binguschat::core;
using namespace std::chrono_literals;

TEST_CASE("items come out in the order they went in")
{
    Queue<int> queue { 4 };

    for (int value : { 1, 2, 3 }) {
        REQUIRE(queue.try_push(int { value }));
    }

    CHECK(queue.try_pop() == 1);
    CHECK(queue.try_pop() == 2);
    CHECK(queue.try_pop() == 3);
    CHECK(queue.try_pop().error() == QueueError::TIMEOUT);
}

TEST_CASE("a failed push leaves the value with the caller")
{
    Queue<std::unique_ptr<int>> queue { 1 };
    REQUIRE(queue.try_push(std::make_unique<int>(1)));

    auto kept = std::make_unique<int>(2);
    CHECK(queue.try_push(std::move(kept)).error() == QueueError::FULL);
    REQUIRE(kept != nullptr);
    CHECK(*kept == 2);

    queue.close();
    CHECK(queue.try_push(std::move(kept)).error() == QueueError::CLOSED);
    CHECK(kept != nullptr);
}

TEST_CASE("waiting operations give up at their deadline")
{
    Queue<int> queue { 1 };
    auto start = Clock::now();

    CHECK(queue.pop_until(start + 20ms).error() == QueueError::TIMEOUT);
    CHECK(Clock::now() - start >= 20ms);

    REQUIRE(queue.try_push(1));
    CHECK(queue.push_until(2, Clock::now() + 20ms).error() == QueueError::TIMEOUT);
    CHECK(queue.size() == 1);
}

TEST_CASE("closing wakes waiters, refuses pushes and still drains what was queued")
{
    Queue<int> queue { 4 };
    REQUIRE(queue.try_push(7));
    queue.close();

    CHECK(queue.try_push(8).error() == QueueError::CLOSED);
    CHECK(queue.try_pop() == 7);
    CHECK(queue.try_pop().error() == QueueError::CLOSED);

    Queue<int> empty { 1 };
    std::jthread waiter { [&] { CHECK(empty.pop_until(Clock::now() + 10s).error() == QueueError::CLOSED); } };
    std::this_thread::sleep_for(10ms);

    auto start = Clock::now();
    empty.close();
    waiter.join();
    CHECK(Clock::now() - start < 5s);
}

TEST_CASE("a waiting push proceeds as soon as there is space")
{
    Queue<int> queue { 1 };
    REQUIRE(queue.try_push(1));

    std::jthread consumer { [&] {
        std::this_thread::sleep_for(10ms);
        CHECK(queue.try_pop() == 1);
    } };

    CHECK(queue.push_until(2, Clock::now() + 5s));
    consumer.join();
    CHECK(queue.try_pop() == 2);
}

TEST_CASE("many producers and consumers neither lose nor duplicate items")
{
    constexpr int PRODUCERS = 4;
    constexpr int ITEMS_PER_PRODUCER = 5000;

    Queue<int> queue { 64 };
    std::atomic<long long> sum = 0;
    std::atomic<int> received = 0;

    {
        std::vector<std::jthread> threads;

        for (int consumer = 0; consumer < 4; ++consumer) {
            threads.emplace_back([&] {
                while (auto item = queue.pop_until(Clock::now() + 10s)) {
                    sum += *item;
                    ++received;
                }
            });
        }

        std::vector<std::jthread> producers;

        for (int producer = 0; producer < PRODUCERS; ++producer) {
            producers.emplace_back([&queue] {
                for (int value = 1; value <= ITEMS_PER_PRODUCER; ++value) {
                    REQUIRE(queue.push_until(int { value }, Clock::now() + 10s));
                }
            });
        }

        producers.clear();
        queue.close();
    }

    constexpr long long EXPECTED = PRODUCERS * (static_cast<long long>(ITEMS_PER_PRODUCER) * (ITEMS_PER_PRODUCER + 1) / 2);
    CHECK(received == PRODUCERS * ITEMS_PER_PRODUCER);
    CHECK(sum == EXPECTED);
}

TEST_CASE("a queue cannot have zero capacity")
{
    CHECK_THROWS_AS(Queue<int> { 0 }, std::invalid_argument);
}

TEST_CASE("the push hook runs on every push and on the first close only")
{
    int calls = 0;
    Queue<int> queue { 2, [&calls] { ++calls; } };

    REQUIRE(queue.try_push(1));
    REQUIRE(queue.push_until(2, Clock::now() + 10ms));
    CHECK(calls == 2);

    CHECK(queue.try_push(3).error() == QueueError::FULL);
    CHECK(calls == 2);

    queue.close();
    queue.close();
    CHECK(calls == 3);

    CHECK(queue.try_push(4).error() == QueueError::CLOSED);
    CHECK(calls == 3);
}
