// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include "binguschat/core/core.hpp"

#include <atomic>
#include <cstddef>
#include <functional>
#include <mutex>
#include <utility>
#include <vector>

namespace binguschat::core::detail {

// Events waiting for the UI. Pushing never blocks the coordinator: past the capacity, events are
// counted and dropped, and the next drain reports EventsDropped so the UI reloads.
//
// The wake callback runs at most once per drain, outside the lock.
class Outbox {
public:
    // `observe` sees every event as it is pushed, on the pushing thread (for the debug log).
    Outbox(std::size_t capacity, std::function<void()> wake, std::function<void(const Event&)> observe = nullptr)
        : capacity_ { capacity }
        , wake_ { std::move(wake) }
        , observe_ { std::move(observe) }
    {
    }

    void push(Event event)
    {
        if (observe_) {
            observe_(event);
        }

        bool notify = false;

        {
            std::scoped_lock lock { mutex_ };

            if (events_.size() < capacity_) {
                events_.push_back(std::move(event));
            } else {
                ++dropped_;
            }

            notify = !wake_pending_;
            wake_pending_ = true;
        }

        if (notify) {
            wake_();
        }
    }

    [[nodiscard]] std::vector<Event> drain()
    {
        std::scoped_lock lock { mutex_ };
        std::vector<Event> events;
        events.swap(events_);

        // The next batch is likely about this big; growing from empty costs reallocations.
        events_.reserve(events.size());

        if (dropped_ > 0) {
            events.emplace_back(EventsDropped { std::exchange(dropped_, 0) });
        }

        wake_pending_ = false;
        return events;
    }

private:
    std::mutex mutex_;
    std::vector<Event> events_;
    std::size_t capacity_;
    std::size_t dropped_ = 0;
    bool wake_pending_ = false;
    std::function<void()> wake_;
    std::function<void(const Event&)> observe_;
};

} // namespace binguschat::core::detail
