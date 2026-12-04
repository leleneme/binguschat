// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

// Background polling (client spec §6, guild connections): every guild is polled at a pace set by
// its ranking tier, for the events that concern the user and counts of everything else.

#include "coordinator.hpp"

#include "validation.hpp"

#include <algorithm>
#include <ranges>
#include <vector>

namespace binguschat::core::detail {

namespace {

    using std::chrono::milliseconds;

    // Guild answers that mean our cursors are of no use there any more.
    bool loses_cursor(const Failure& failure)
    {
        return failure.kind == FailureKind::SERVER && (failure.code == "resync_required" || failure.code == "invalid_cursor");
    }

    GuildNotice to_notice(net::guild_api::EventFrame&& frame)
    {
        std::optional<Message> message = frame.type.starts_with("message.") ? parse_message(frame.data.str) : std::nullopt;

        return GuildNotice {
            .cursor = std::move(frame.cursor),
            .type = std::move(frame.type),
            .channel_id = std::move(frame.channel_id),
            .resource_id = std::move(frame.resource_id),
            .revision = frame.revision,
            .data = std::move(frame.data.str),
            .message = std::move(message),
        };
    }

} // namespace

void Coordinator::handle_view(ViewGuild&& command)
{
    auto found = guilds_.find(command.origin);

    if (found == guilds_.end()) {
        return;
    }

    PollStats& stats = found->second.poll;
    stats.last_viewed = wall_now();
    stats.tier = next_tier(stats.tier, target_tier(stats, wall_now()), false);
    save_poll_stats(command.origin);

    // The user is looking: the guild gets a live socket.
    activate(command.origin);
}

void Coordinator::run_polls()
{
    WallTime now = wall_now();

    // Collected first: starting a poll can fail and lose the guild.
    std::vector<std::string> due;

    // Active guilds have their socket instead.
    for (const auto& [origin, poll] : polls_) {
        if (!poll.in_flight && now >= poll.next_attempt && !live_.contains(origin)) {
            due.push_back(origin);
        }
    }

    for (const auto& origin : due) {
        start_poll(origin);
    }
}

void Coordinator::start_poll(const std::string& origin)
{
    auto found = guilds_.find(origin);

    if (found == guilds_.end()) {
        polls_.erase(origin);
        return;
    }

    const PollStats& stats = found->second.poll;
    Polling& poll = polls_[origin];

    // From the poll cursor; else from the loaded state, so nothing after it is missed; else (and
    // after the guild dropped our cursors) from the guild's current head.
    std::optional<std::string> after;

    if (!poll.from_head) {
        if (stats.poll_cursor && is_cursor(*stats.poll_cursor)) {
            after = stats.poll_cursor;
        } else if (stats.state_cursor && is_cursor(*stats.state_cursor)) {
            after = stats.state_cursor;
        }
    }

    RequestId request = internal_request();
    poll.in_flight = true;
    flows_[request.value] = PollFlow { .origin = origin };
    send_guild(request, origin, net::guild_api::poll(origin, after, long_poll_wait(stats.tier)));
}

void Coordinator::advance(RequestId request, PollFlow& flow, net::HttpResult&& result)
{
    auto answer = net::decode_response<net::guild_api::PollResponse>(std::move(result));

    if (!answer) {
        fail(request, failure_from(answer.error()));
        return;
    }

    if (answer->v != 1 || !is_cursor(answer->cursor) || answer->retention_seconds <= 0
        || !std::ranges::all_of(answer->relevant, [](const auto& frame) { return is_cursor(frame.cursor); })) {
        fail(request, Failure { .kind = FailureKind::PROTOCOL, .code = "unexpected_response", .message = "malformed poll answer" });
        return;
    }

    std::string origin = flow.origin;
    flows_.erase(request.value);
    polled(origin, std::move(*answer));
}

void Coordinator::polled(const std::string& origin, net::guild_api::PollResponse&& answer)
{
    auto found = guilds_.find(origin);

    // Lost while the poll was in flight (perhaps by this very answer's status).
    if (found == guilds_.end()) {
        polls_.erase(origin);
        return;
    }

    WallTime now = wall_now();
    PollStats& stats = found->second.poll;
    Polling& poll = polls_[origin];
    bool concerning = !answer.relevant.empty();
    PollTier tier = stats.tier;

    poll.in_flight = false;
    poll.failures = 0;
    poll.answered = true;
    poll.from_head = false;
    constexpr std::int64_t MAX_RETENTION_SECONDS = 30LL * 24 * 60 * 60;
    poll.max_pause = std::chrono::seconds { std::min(answer.retention_seconds, MAX_RETENTION_SECONDS) } / 2;

    bool moved = stats.poll_cursor != answer.cursor;
    stats.poll_cursor = std::move(answer.cursor);

    if (answer.activity.events > 0) {
        observe(stats.activity, static_cast<double>(answer.activity.events), now, ACTIVITY_HALF_LIFE);
    }

    if (concerning) {
        observe(stats.relevance, static_cast<double>(answer.relevant.size()), now, RELEVANCE_HALF_LIFE);
        stats.last_concerning = now;
    }

    stats.tier = next_tier(stats.tier, target_tier(stats, now), concerning);

    if (moved || stats.tier != tier) {
        save_poll_stats(origin);
    }

    if (answer.activity.events > 0 || concerning) {
        GuildActivity activity { .origin = origin, .notices = { }, .events = answer.activity.events, .channels = { } };
        activity.notices.reserve(answer.relevant.size());

        for (auto& frame : answer.relevant) {
            activity.notices.push_back(to_notice(std::move(frame)));
        }

        for (auto& channel : answer.activity.channels) {
            activity.channels.push_back(ChannelActivity { .channel_id = std::move(channel.channel_id), .messages = channel.messages });
        }

        outbox_->push(std::move(activity));
    }

    // An answer cut short means more is waiting: ask again at once.
    schedule_poll(origin, answer.more);
}

void Coordinator::poll_failed(const PollFlow& flow, const Failure& failure)
{
    auto found = polls_.find(flow.origin);
    auto record = guilds_.find(flow.origin);

    if (found == polls_.end() || record == guilds_.end()) {
        return;
    }

    Polling& poll = found->second;
    poll.in_flight = false;

    // The guild no longer has what follows our cursors: what was missed is gone, so start again
    // from its head, and load its state again so nothing shown is stale.
    if (loses_cursor(failure)) {
        PollStats& stats = record->second.poll;
        stats.poll_cursor.reset();
        stats.state_cursor.reset();
        save_poll_stats(flow.origin);

        poll.from_head = true;
        poll.next_attempt = wall_now();
        load_guild(flow.origin);
        return;
    }

    // A lost session was already handled on the guild-call path; anything else backs off like upkeep.
    poll.next_attempt = retry_at(++poll.failures, failure);
}

void Coordinator::schedule_poll(const std::string& origin, bool now)
{
    auto found = guilds_.find(origin);

    if (found == guilds_.end()) {
        return;
    }

    Polling& poll = polls_[origin];

    // A poll in flight schedules the next one when it answers.
    if (poll.in_flight) {
        return;
    }

    if (now) {
        poll.next_attempt = wall_now();
        return;
    }

    // ±10% so guilds spread out, and never longer than half the guild's event retention.
    milliseconds pause = poll_pause(found->second.poll.tier);
    pause = pause - pause / 10 + jitter(pause / 5);

    if (poll.max_pause) {
        pause = std::min(pause, *poll.max_pause);
    }

    poll.next_attempt = wall_now() + pause;
}

void Coordinator::save_poll_stats(const std::string& origin)
{
    // The cursor must not get ahead of the state saved with it.
    flush_state(origin);

    if (auto found = guilds_.find(origin); found != guilds_.end()) {
        save(storage::SavePollStats { origin, found->second.poll });
    }
}

} // namespace binguschat::core::detail
