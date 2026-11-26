// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include "binguschat/core/fatal.hpp"
#include "binguschat/core/queue.hpp"
#include "binguschat/core/time.hpp"

#include <algorithm>
#include <chrono>
#include <concepts>
#include <exception>
#include <format>
#include <future>
#include <memory>
#include <optional>
#include <stop_token>
#include <string>
#include <thread>
#include <utility>

namespace binguschat::core {

// What an actor does with its messages. Any type with handle(Message&&) qualifies; no base class.
template <typename B, typename Message>
concept Behavior = requires(B& behavior, Message&& message) { behavior.handle(std::move(message)); };

// Optional: behaviors with timers report their earliest deadline, and are called when it passes.
template <typename B>
concept HasDeadlines = requires(B& behavior, Deadline now) {
    { behavior.next_deadline() } -> std::same_as<std::optional<Deadline>>;
    behavior.on_deadline(now);
};

// Optional: called on the actor's own thread just before it exits, to release what it owns.
template <typename B>
concept HasStop = requires(B& behavior) { behavior.on_stop(); };

// Optional: receives each message still queued when the actor stops, on the actor's thread before
// on_stop. For behaviors that promise every request an answer, even a refusal.
template <typename B, typename Message>
concept HasUnhandled = requires(B& behavior, Message&& message) { behavior.on_unhandled(std::move(message)); };

// Optional: behaviors that wait on their own event source (sockets, for example) instead of the
// inbox. The actor then calls wait_until(deadline) to sleep, and handles queued messages between
// waits. wake() is called from other threads whenever a message arrives or the inbox closes; it
// must make the current wait_until, or the next one if none is in progress, return promptly. It
// must be cheap, must not block and is the only member other threads ever call.
template <typename B>
concept HasWait = requires(B& behavior, Deadline deadline) {
    behavior.wait_until(deadline);
    { behavior.wake() } noexcept;
};

// A cheap, copyable handle for sending to an actor from any thread.
template <std::movable Message>
class Address {
public:
    explicit Address(std::shared_ptr<Queue<Message>> inbox)
        : inbox_ { std::move(inbox) }
    {
    }

    // Never blocks. The message is moved from only on success; FULL and CLOSED leave it with the caller.
    [[nodiscard]] std::expected<void, QueueError> send(Message&& message) const
    {
        return inbox_->try_push(std::move(message));
    }

    // Never blocks or fails for capacity; for replies to work the actor started.
    [[nodiscard]] std::expected<void, QueueError> reply(Message&& message) const
    {
        return inbox_->force_push(std::move(message));
    }

    [[nodiscard]] std::expected<void, QueueError> send_until(Message&& message, Deadline deadline) const
    {
        return inbox_->push_until(std::move(message), deadline);
    }

private:
    std::shared_ptr<Queue<Message>> inbox_;
};

// Optional: called once on the actor's own thread before any message, with the actor's address, so
// the behavior can hand it to the work it starts (for example, completions that report back).
template <typename B, typename Message>
concept HasStart = requires(B& behavior, Address<Message> self) { behavior.on_start(std::move(self)); };

// A thread that owns its state (the behavior) and only receives messages through its inbox.
//
// The behavior is moved in before the thread starts and from then on is touched only by that thread.
// Other threads communicate through Address<Message>. Stopping closes the inbox, requests the stop
// and joins; queued messages that have not started are discarded, or given to on_unhandled. An exception escaping the behavior
// is a bug and aborts the process with the actor's name.
//
// By default the thread sleeps on its inbox. A behavior satisfying HasWait sleeps on its own source
// instead and is woken through wake() when messages arrive.
template <std::movable Message, Behavior<Message> B>
class Actor {
public:
    static constexpr std::chrono::milliseconds DEFAULT_STOP_TIMEOUT { 5000 };

    // Upper bound on a wait, so a stop request is noticed even if nothing else happens.
    static constexpr std::chrono::milliseconds IDLE_WAIT { 1000 };

    Actor(std::string name, std::size_t capacity, B behavior)
        : name_ { std::move(name) }
        , inbox_ { make_inbox(capacity) }
        , behavior_ { std::move(behavior) }
        , exited_future_ { exited_.get_future() }
        , thread_ { [this](std::stop_token stop) { run(stop); } }
    {
    }

    Actor(const Actor&) = delete;
    Actor& operator=(const Actor&) = delete;
    Actor(Actor&&) = delete;
    Actor& operator=(Actor&&) = delete;

    ~Actor()
    {
        stop(DEFAULT_STOP_TIMEOUT);
    }

    [[nodiscard]] Address<Message> address() const
    {
        return Address<Message> { inbox_ };
    }

    [[nodiscard]] const std::string& name() const noexcept
    {
        return name_;
    }

    // Stops the actor and joins its thread. Idempotent. Must not be called from the actor itself.
    void stop(std::chrono::milliseconds timeout)
    {
        if (!thread_.joinable()) {
            return;
        }

        if (std::this_thread::get_id() == thread_.get_id()) {
            fatal(std::format("actor '{}' tried to stop itself", name_));
        }

        // Close first: once the thread sees the stop request, nothing more can arrive, so draining
        // the inbox for on_unhandled sees every message.
        inbox_->close();
        thread_.request_stop();

        // std::jthread cannot join with a timeout, so wait for the exit signal first. A thread that
        // does not stop is a bug; detaching it would leave it running on freed memory.
        if (exited_future_.wait_for(timeout) == std::future_status::timeout) {
            fatal(std::format("actor '{}' did not stop within {}", name_, timeout));
        }

        thread_.join();
    }

private:
    std::shared_ptr<Queue<Message>> make_inbox(std::size_t capacity)
    {
        if constexpr (HasWait<B>) {
            // Runs only after a push, so never before the constructor finishes; and never after
            // stop() closes the inbox, so never after the behavior is gone.
            return std::make_shared<Queue<Message>>(capacity, [this] { behavior_.wake(); });
        } else {
            return std::make_shared<Queue<Message>>(capacity);
        }
    }

    Deadline next_wake()
    {
        Deadline wake = Clock::now() + IDLE_WAIT;

        if constexpr (HasDeadlines<B>) {
            if (auto next = behavior_.next_deadline()) {
                wake = std::min(wake, *next);
            }
        }

        return wake;
    }

    void run_due_deadlines()
    {
        if constexpr (HasDeadlines<B>) {
            Deadline now = Clock::now();

            if (auto next = behavior_.next_deadline(); next && *next <= now) {
                behavior_.on_deadline(now);
            }
        }
    }

    void run(std::stop_token stop)
    {
        try {
            if constexpr (HasStart<B, Message>) {
                behavior_.on_start(Address<Message> { inbox_ });
            }

            loop(stop);

            if constexpr (HasUnhandled<B, Message>) {
                while (auto message = inbox_->try_pop()) {
                    behavior_.on_unhandled(std::move(*message));
                }
            }

            if constexpr (HasStop<B>) {
                behavior_.on_stop();
            }
        } catch (const std::exception& error) {
            fatal(std::format("actor '{}' failed: {}", name_, error.what()));
        } catch (...) {
            fatal(std::format("actor '{}' failed with an unknown exception", name_));
        }

        exited_.set_value();
    }

    void loop(const std::stop_token& stop)
    {
        if constexpr (HasWait<B>) {
            wait_loop(stop);
        } else {
            inbox_loop(stop);
        }
    }

    void inbox_loop(const std::stop_token& stop)
    {
        while (!stop.stop_requested()) {
            auto message = inbox_->pop_until(next_wake());

            if (message) {
                behavior_.handle(std::move(*message));
            } else if (message.error() == QueueError::CLOSED) {
                return;
            }

            run_due_deadlines();
        }
    }

    void wait_loop(const std::stop_token& stop)
    {
        while (!stop.stop_requested()) {
            // At most one inbox's worth per round, so a flood of messages cannot starve the
            // behavior's own event source.
            for (std::size_t handled = 0; handled < inbox_->capacity(); ++handled) {
                auto message = inbox_->try_pop();

                if (message) {
                    behavior_.handle(std::move(*message));
                    continue;
                }

                if (message.error() == QueueError::CLOSED) {
                    return;
                }

                break;
            }

            run_due_deadlines();
            behavior_.wait_until(next_wake());
        }
    }

    std::string name_;
    std::shared_ptr<Queue<Message>> inbox_;
    B behavior_;
    std::promise<void> exited_;
    std::future<void> exited_future_;

    // Last: the thread starts only once everything it uses exists.
    std::jthread thread_;
};

} // namespace binguschat::core
