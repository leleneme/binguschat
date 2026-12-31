// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "outgoing_queue.hpp"

#include <algorithm>
#include <set>
#include <utility>

namespace binguschat::core::detail {

namespace {

    std::string_view id_of(const Outgoing& outgoing)
    {
        return outgoing.message.client_message_id;
    }

} // namespace

Outgoing& OutgoingQueue::add(PendingMessage message, WallTime next_attempt)
{
    return messages_.emplace_back(Outgoing { .message = std::move(message), .next_attempt = next_attempt, .in_flight = false });
}

Outgoing* OutgoingQueue::find(std::string_view client_message_id)
{
    auto found = std::ranges::find(messages_, client_message_id, id_of);
    return found == messages_.end() ? nullptr : &*found;
}

bool OutgoingQueue::contains(std::string_view client_message_id) const
{
    return std::ranges::find(messages_, client_message_id, id_of) != messages_.end();
}

std::optional<PendingMessage> OutgoingQueue::remove(std::string_view client_message_id)
{
    auto found = std::ranges::find(messages_, client_message_id, id_of);

    if (found == messages_.end()) {
        return std::nullopt;
    }

    PendingMessage message = std::move(found->message);
    messages_.erase(found);

    return message;
}

std::vector<PendingMessage> OutgoingQueue::pending_in(const std::string& origin, const std::string& channel_id) const
{
    std::vector<PendingMessage> pending;

    for (const auto& outgoing : messages_) {
        if (outgoing.message.origin == origin && outgoing.message.channel_id == channel_id) {
            pending.push_back(outgoing.message);
        }
    }

    return pending;
}

std::vector<std::string> OutgoingQueue::due(WallTime now) const
{
    std::set<std::pair<std::string, std::string>> busy;
    std::vector<std::string> due;

    for (const auto& outgoing : messages_) {
        if (outgoing.message.state == PendingState::FAILED) {
            continue;
        }

        if (!busy.emplace(outgoing.message.origin, outgoing.message.channel_id).second) {
            continue;
        }

        if (!outgoing.in_flight && now >= outgoing.next_attempt) {
            due.push_back(outgoing.message.client_message_id);
        }
    }

    return due;
}

std::optional<WallTime> OutgoingQueue::next_deadline() const
{
    std::set<std::pair<std::string, std::string>> busy;
    std::optional<WallTime> earliest;

    for (const auto& outgoing : messages_) {
        if (outgoing.message.state == PendingState::FAILED || !busy.emplace(outgoing.message.origin, outgoing.message.channel_id).second) {
            continue;
        }

        if (!outgoing.in_flight && (!earliest || outgoing.next_attempt < *earliest)) {
            earliest = outgoing.next_attempt;
        }
    }

    return earliest;
}

void OutgoingQueue::retry_now(const std::string& origin, WallTime now)
{
    for (auto& outgoing : messages_) {
        if (outgoing.message.origin == origin) {
            outgoing.next_attempt = std::min(outgoing.next_attempt, now);
        }
    }
}

void OutgoingQueue::clear()
{
    messages_.clear();
}

} // namespace binguschat::core::detail
