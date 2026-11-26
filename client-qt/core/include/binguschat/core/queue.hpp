// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include "binguschat/core/time.hpp"

#include <concepts>
#include <condition_variable>
#include <cstddef>
#include <deque>
#include <expected>
#include <functional>
#include <mutex>
#include <stdexcept>

namespace binguschat::core {

enum class QueueError {
    FULL,
    CLOSED,
    TIMEOUT,
};

// A bounded multi-producer, multi-consumer FIFO queue: the inbox of every actor.
//
// Pushes never lose a value: a failed push leaves it with the caller. Closing wakes every waiter and
// makes later pushes fail with CLOSED; items already queued can still be popped, after which pops
// fail with CLOSED too. Every blocking operation takes a deadline.
//
// An optional on_push hook runs after every successful push and on the first close, while the
// queue's lock is held. It lets a consumer that sleeps on something else (a socket poll) be woken.
// It must be quick, must not block and must not touch the queue. Holding the lock means that once
// close() returns, the hook will never run again.
template <std::movable T>
class Queue {
public:
    explicit Queue(std::size_t capacity, std::function<void()> on_push = { })
        : on_push_ { std::move(on_push) }
        , capacity_ { capacity }
    {
        if (capacity == 0) {
            throw std::invalid_argument { "queue capacity must be positive" };
        }
    }

    Queue(const Queue&) = delete;
    Queue& operator=(const Queue&) = delete;
    Queue(Queue&&) = delete;
    Queue& operator=(Queue&&) = delete;
    ~Queue() = default;

    // Pushes without waiting. The value is moved from only on success.
    [[nodiscard]] std::expected<void, QueueError> try_push(T&& value)
    {
        {
            std::scoped_lock lock { mutex_ };

            if (closed_) {
                return std::unexpected { QueueError::CLOSED };
            }

            if (items_.size() >= capacity_) {
                return std::unexpected { QueueError::FULL };
            }

            items_.push_back(std::move(value));
            notify_hook();
        }

        not_empty_.notify_one();
        return { };
    }

    // Pushes even when full; for replies to work the consumer started, which that work bounds.
    // The value is moved from only on success.
    [[nodiscard]] std::expected<void, QueueError> force_push(T&& value)
    {
        {
            std::scoped_lock lock { mutex_ };

            if (closed_) {
                return std::unexpected { QueueError::CLOSED };
            }

            items_.push_back(std::move(value));
            notify_hook();
        }

        not_empty_.notify_one();
        return { };
    }

    // Waits for space until the deadline. The value is moved from only on success.
    [[nodiscard]] std::expected<void, QueueError> push_until(T&& value, Deadline deadline)
    {
        {
            std::unique_lock lock { mutex_ };
            bool ready = not_full_.wait_until(lock, deadline, [this] { return closed_ || items_.size() < capacity_; });

            if (closed_) {
                return std::unexpected { QueueError::CLOSED };
            }

            if (!ready) {
                return std::unexpected { QueueError::TIMEOUT };
            }

            items_.push_back(std::move(value));
            notify_hook();
        }

        not_empty_.notify_one();
        return { };
    }

    [[nodiscard]] std::expected<T, QueueError> try_pop()
    {
        return pop_until(Deadline::min());
    }

    // Waits for an item until the deadline. Fails with TIMEOUT, or CLOSED once closed and empty.
    [[nodiscard]] std::expected<T, QueueError> pop_until(Deadline deadline)
    {
        std::unique_lock lock { mutex_ };
        bool ready = not_empty_.wait_until(lock, deadline, [this] { return closed_ || !items_.empty(); });

        if (items_.empty()) {
            // Woken with nothing to take means the queue was closed; otherwise the deadline passed.
            return std::unexpected { ready || closed_ ? QueueError::CLOSED : QueueError::TIMEOUT };
        }

        T item = std::move(items_.front());
        items_.pop_front();
        lock.unlock();

        not_full_.notify_one();
        return item;
    }

    // Idempotent.
    void close()
    {
        {
            std::scoped_lock lock { mutex_ };

            if (closed_) {
                return;
            }

            closed_ = true;
            notify_hook();
        }

        not_empty_.notify_all();
        not_full_.notify_all();
    }

    [[nodiscard]] bool closed() const
    {
        std::scoped_lock lock { mutex_ };
        return closed_;
    }

    [[nodiscard]] std::size_t size() const
    {
        std::scoped_lock lock { mutex_ };
        return items_.size();
    }

    [[nodiscard]] std::size_t capacity() const noexcept
    {
        return capacity_;
    }

private:
    void notify_hook() const
    {
        if (on_push_) {
            on_push_();
        }
    }

    std::function<void()> on_push_;
    mutable std::mutex mutex_;
    std::condition_variable not_empty_;
    std::condition_variable not_full_;
    std::deque<T> items_;
    std::size_t capacity_;
    bool closed_ = false;
};

} // namespace binguschat::core
