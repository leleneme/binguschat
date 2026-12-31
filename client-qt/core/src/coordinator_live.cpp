// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "coordinator.hpp"

#include "backoff.hpp"
#include "net/json.hpp"
#include "validation.hpp"

#include <algorithm>
#include <format>
#include <ranges>

namespace binguschat::core::detail {

namespace {

    using namespace std::chrono_literals;
    using std::chrono::milliseconds;

    // A guild stays active this long after the last ViewGuild.
    constexpr milliseconds ACTIVE_TIMEOUT = std::chrono::minutes { 10 };

    constexpr std::size_t MAX_ACTIVE = 3;

    constexpr milliseconds RECONNECT_MIN = 1s;
    constexpr milliseconds RECONNECT_MAX = 1min;
    constexpr Backoff RECONNECT_BACKOFF { RECONNECT_MIN, RECONNECT_MAX, 6 };
    constexpr auto STABLE_SOCKET = 30s;

    // How often to look whether a guild on another protocol version was updated.
    constexpr milliseconds OUTDATED_RETRY = 5min;

    // The applied cursor is saved at most this often while events stream in, and when the socket ends.
    constexpr milliseconds SAVE_INTERVAL = 30s;

    // Close codes the guild sends (guild spec §9).
    constexpr int CLOSE_INVALID_SESSION = 4001;
    constexpr int CLOSE_REMOVED = 4003;
    constexpr int CLOSE_REPLACED = 4004;
    constexpr int CLOSE_REVALIDATION_REQUIRED = 4009;

    bool mentions(const std::string& data, const std::string& member_id)
    {
        auto message = net::parse_json<net::guild_api::MessageMentions>(data);
        return message && std::ranges::contains(message->mentions, member_id);
    }

    // Events whose meaning for this client cannot be applied in place: the guild's state loads again.
    bool reloads_state(std::string_view type)
    {
        return type == "guild.updated" || type.starts_with("channel.") || type.starts_with("role.") ||
            type.starts_with("emoji.");
    }

    // For a canonical guild origin, resuming after `after` when given.
    std::optional<std::string> event_socket_url(const std::string& origin, const std::optional<std::string>& after)
    {
        std::string url;

        if (origin.starts_with("https://")) {
            url = "wss://" + origin.substr(8);
        } else if (origin.starts_with("http://")) {
            url = "ws://" + origin.substr(7);
        } else {
            return std::nullopt;
        }

        url += "/api/v1/events";

        // Cursors are decimal digits (checked by the coordinator), so they need no escaping.
        if (after) {
            url += "?after=" + *after;
        }

        return url;
    }

} // namespace

void Coordinator::activate(const std::string& origin)
{
    if (live_.contains(origin) || !guilds_.contains(origin)) {
        return;
    }

    // Room for one more: the least recently viewed active guild goes back to polling.
    while (live_.size() >= MAX_ACTIVE) {
        auto oldest = std::ranges::min_element(live_, { }, [this](const auto& entry) {
            return guilds_.at(entry.first).poll.last_viewed.value_or(WallTime { });
        });

        deactivate(oldest->first);
    }

    live_.emplace(origin, Live { });
    connect_live(origin);
}

void Coordinator::deactivate(const std::string& origin)
{
    auto found = live_.find(origin);

    if (found == live_.end()) {
        return;
    }

    // Closes the socket normally. Nothing keeps the voice states current any more.
    live_.erase(found);
    buffered_.erase(origin);
    drop_voice_states(origin);
    drop_presences(origin);
    drop_typing(origin);

    // Background polling continues from the last event applied.
    if (auto guild = guilds_.find(origin); guild != guilds_.end()) {
        PollStats& stats = guild->second.poll;

        if (stats.state_cursor) {
            stats.poll_cursor = stats.state_cursor;
        }

        save_poll_stats(origin);
        schedule_poll(origin, false);
    }
}

void Coordinator::run_live()
{
    WallTime now = wall_now();
    std::vector<std::string> expired;
    std::vector<std::string> reconnect;

    for (const auto& [origin, live] : live_) {
        const PollStats& stats = guilds_.at(origin).poll;

        if (now >= stats.last_viewed.value_or(WallTime { }) + ACTIVE_TIMEOUT) {
            expired.push_back(origin);
        } else if (!live.socket && !live.awaiting_state && now >= live.reconnect_at) {
            reconnect.push_back(origin);
        }
    }

    for (const auto& origin : expired) {
        deactivate(origin);
    }

    for (const auto& origin : reconnect) {
        connect_live(origin);
    }
}

std::optional<WallTime> Coordinator::next_live_deadline() const
{
    std::optional<WallTime> earliest;

    for (const auto& [origin, live] : live_) {
        WallTime expires = guilds_.at(origin).poll.last_viewed.value_or(WallTime { }) + ACTIVE_TIMEOUT;
        WallTime next = !live.socket && !live.awaiting_state ? std::min(expires, live.reconnect_at) : expires;

        if (!earliest || next < *earliest) {
            earliest = next;
        }
    }

    return earliest;
}

void Coordinator::connect_live(const std::string& origin)
{
    auto found = live_.find(origin);

    if (found == live_.end()) {
        return;
    }

    const PollStats& stats = guilds_.at(origin).poll;
    auto state = states_.find(origin);

    // A cached state is only shown: the socket never resumes from it.
    bool has_state = state != states_.end() && !state->second->cached && stats.state_cursor && is_cursor(*stats.state_cursor);

    // Background polling saw events whose content was never fetched: the state must load again,
    // and the socket starts after the new state's cursor.
    bool polled_past = has_state && stats.poll_cursor && is_cursor(*stats.poll_cursor)
        && cursor_after(*stats.poll_cursor, *stats.state_cursor);

    // A load already running is as fresh as a new one would be.
    if (loading_.contains(origin)) {
        found->second.awaiting_state = true;
        return;
    }

    if (!has_state || polled_past) {
        found->second.awaiting_state = true;
        load_guild(origin);
        return;
    }

    open_socket(origin);
}

void Coordinator::open_socket(const std::string& origin)
{
    Live& live = live_.at(origin);
    const storage::GuildRecord& record = guilds_.at(origin);
    auto url = event_socket_url(origin, record.poll.state_cursor);

    live.awaiting_state = false;
    live.ready = false;
    live.generation = next_generation_++;

    if (!url) {
        reconnect_later(origin, std::nullopt);
        return;
    }

    if (debug_ && debug_->recording()) {
        debug_->add(DebugEntry { .id = 0,
            .at = { },
            .channel = DebugChannel::NETWORK,
            .direction = DebugDirection::SENT,
            .kind = "WebSocket",
            .summary = std::format("connect {}", *url),
            .answers = std::nullopt,
            .metadata = { { "URL", *url }, { "Guild", origin } },
            .raw = std::format("GET {}\nAuthorization: <redacted>\n", *url) });
    }

    auto self = *self_;
    std::uint64_t generation = live.generation;

    net::SocketSink sink = [self, origin, generation](net::SocketEvent& event) {
        SocketReport report { origin, generation, std::move(event) };

        if (self.send(std::move(report))) {
            return true;
        }

        // Not taken: the socket keeps the event and decides what to do with it.
        event = std::move(report.event);
        return false;
    };

    live.socket = std::make_unique<net::WebSocket>(std::format("socket {}", origin),
        net::WebSocketConfig {
            .url = std::move(*url),
            .token = record.token,
            .headers = { { net::PROTOCOL_HEADER, std::to_string(net::guild_api::PROTOCOL_VERSION) } },
        },
        std::move(sink));
}

void Coordinator::handle_socket(SocketReport&& report)
{
    if (debug_ && debug_->recording()) {
        record_socket(report);
    }

    auto found = live_.find(report.origin);

    // From a socket that was since closed or replaced.
    if (found == live_.end() || found->second.generation != report.generation || !found->second.socket) {
        return;
    }

    if (auto* frame = std::get_if<net::SocketFrame>(&report.event)) {
        socket_frame(report.origin, std::move(frame->text));
    } else {
        socket_closed(report.origin, std::get<net::SocketClosed>(std::move(report.event)));
    }
}

void Coordinator::record_socket(const SocketReport& report)
{
    DebugEntry entry { .id = 0,
        .at = { },
        .channel = DebugChannel::NETWORK,
        .direction = DebugDirection::RECEIVED,
        .kind = "WebSocket",
        .summary = { },
        .answers = std::nullopt,
        .metadata = { { "Guild", report.origin } },
        .raw = { } };

    if (const auto* frame = std::get_if<net::SocketFrame>(&report.event)) {
        auto head = net::parse_json<net::guild_api::FrameHead>(frame->text);
        std::string op = head ? head->op : std::string { "?" };
        auto event = net::parse_json<net::guild_api::EventFrame>(frame->text);

        entry.summary = event && op == "event" ? std::format("event {} @{} — {}", event->type, event->cursor, report.origin)
                                               : std::format("{} — {}", op, report.origin);
        entry.metadata.push_back({ "Op", op });

        if (event && op == "event") {
            entry.metadata.push_back({ "Type", event->type });
            entry.metadata.push_back({ "Cursor", event->cursor });
        }

        entry.metadata.push_back({ "Size", std::format("{} bytes", frame->text.size()) });
        entry.raw = debug_json(frame->text);
    } else {
        const auto& closed = std::get<net::SocketClosed>(report.event);
        std::string code = closed.code ? std::to_string(*closed.code) : std::string { "none" };

        entry.summary = std::format("closed {} — {}", code, report.origin);
        entry.metadata.push_back({ "Close code", code });
        entry.metadata.push_back({ "Reason", closed.reason });

        if (closed.refused) {
            entry.metadata.push_back({ "Refused with", std::to_string(closed.refused->status) });
        }

        if (closed.error) {
            entry.metadata.push_back({ "Error", std::string { net::to_string(closed.error->kind) } });
            entry.raw = closed.error->detail;
        }
    }

    debug_->add(std::move(entry));
}

void Coordinator::socket_frame(const std::string& origin, std::string&& text)
{
    Live& live = live_.at(origin);
    auto head = net::parse_json<net::guild_api::FrameHead>(text);

    if (head && head->v == 1 && head->op == "ready") {
        if (net::parse_json<net::guild_api::ReadyFrame>(text)) {
            live.ready = true;
            live.ready_at = wall_now();
            load_voice_states(origin);
            load_presences(origin);

            if (outdated_.contains(origin)) {
                load_guild(origin);
            }

            // The state loaded again because events were missed: so were messages.
            if (live.fresh_state) {
                live.fresh_state = false;
                reload_windows(origin);
            }

            return;
        }
    } else if (head && head->v == 1 && head->op == "event") {
        auto frame = net::parse_json<net::guild_api::EventFrame>(text);

        if (frame && is_cursor(frame->cursor)) {
            apply_event(origin, std::move(*frame));
            return;
        }
    } else if (head && head->v == 1 && head->op == "voice") {
        auto frame = net::parse_json<net::guild_api::VoiceStateData>(text);

        if (frame && apply_voice_frame(origin, std::move(*frame))) {
            return;
        }
    } else if (head && head->v == 1 && head->op == "typing") {
        auto frame = net::parse_json<net::guild_api::TypingData>(text);

        if (frame && apply_typing_frame(origin, std::move(*frame))) {
            return;
        }
    } else if (head && head->v == 1 && head->op == "presence") {
        auto frame = net::parse_json<net::guild_api::PresenceData>(text);

        if (frame && apply_presence_frame(origin, std::move(*frame))) {
            return;
        }
    } else if (head && head->v == 1) {
        // An operation this client does not know yet.
        return;
    }

    // Broken frames end the connection; resuming from the last applied event loses nothing.
    live.socket.reset();
    reconnect_later(origin, std::nullopt);
}

void Coordinator::socket_closed(const std::string& origin, net::SocketClosed&& closed)
{
    Live& live = live_.at(origin);
    live.socket.reset();
    live.ready = false;
    save_poll_stats(origin);

    if (closed.code == CLOSE_INVALID_SESSION) {
        lose_guild(origin, Failure { .kind = FailureKind::SERVER, .code = "invalid_session", .message = "the guild ended the session" });
        return;
    }

    if (closed.code == CLOSE_REMOVED) {
        lose_guild(origin, Failure { .kind = FailureKind::SERVER, .code = "membership_ended", .message = "removed from the guild" });
        return;
    }

    // Another connection with this session took over; it is not ours to fight. Poll instead.
    if (closed.code == CLOSE_REPLACED) {
        deactivate(origin);
        return;
    }

    if (closed.code == CLOSE_REVALIDATION_REQUIRED) {
        revalidate_soon(origin);
        reconnect_later(origin, std::nullopt);
        return;
    }

    if (closed.refused) {
        net::HttpResult result { std::move(*closed.refused) };

        // The same session signals as any guild answer: lost sessions, revalidation.
        observe_guild_response(origin, result);

        if (!live_.contains(origin)) {
            return;
        }

        net::ApiProblem problem = net::problem_from(*result);
        int status = result->status;

        // The guild cannot resume from our cursor: load the state again and start after it. libcurl
        // may drop a refused upgrade's body, so the status alone decides (409 and 400 mean only this).
        if (status == 409 || status == 400) {
            guilds_.at(origin).poll.state_cursor.reset();
            live_.at(origin).awaiting_state = true;
            load_guild(origin);
            return;
        }

        // Without the body, a refusal of the session or of our version does not say why. An ordinary guild request
        // does, and the guild-call path then acts on it (lost session, revalidation).
        if ((status == 401 || status == 403 || status == 426) && problem.error.code == "unexpected_response" && !polls_[origin].in_flight) {
            start_poll(origin);
        }

        if (!live_.contains(origin)) {
            return;
        }

        reconnect_later(origin, problem.retry_after);
        return;
    }

    reconnect_later(origin, std::nullopt);
}

void Coordinator::reconnect_later(const std::string& origin, std::optional<std::chrono::seconds> retry_after)
{
    Live& live = live_.at(origin);

    // Only a socket that stayed up a while counts as working: one the guild closes right after ready
    // keeps backing off rather than replaying everything every second.
    if (live.ready_at && wall_now() - *live.ready_at >= STABLE_SOCKET) {
        live.failures = 0;
    }

    live.ready_at.reset();

    // 1, 2, 4 ... seconds up to a minute, each shortened by up to a fifth, never sooner than asked.
    milliseconds delay = RECONNECT_BACKOFF.delay(live.failures);
    milliseconds wait = delay - jitter(delay / 5);

    if (retry_after) {
        wait = std::max<milliseconds>(wait, *retry_after);
    }

    if (outdated_.contains(origin)) {
        wait = std::max(wait, OUTDATED_RETRY);
    }

    ++live.failures;
    live.reconnect_at = wall_now() + wait;
}

void Coordinator::apply_event(const std::string& origin, net::guild_api::EventFrame&& frame)
{
    // The state is being replaced; apply what arrives on top of the new one.
    if (loading_.contains(origin)) {
        buffered_[origin].push_back(std::move(frame));
        return;
    }

    storage::GuildRecord& record = guilds_.at(origin);
    PollStats& stats = record.poll;

    // Delivery is at least once, and a new state may already include the event.
    if (stats.state_cursor && is_cursor(*stats.state_cursor) && !cursor_after(frame.cursor, *stats.state_cursor)) {
        return;
    }

    WallTime now = wall_now();
    const std::string& self = record.guild.member_id;
    bool concerning = ((frame.type == "message.created" || frame.type == "message.updated") && mentions(frame.data.str, self))
        || ((frame.type == "member.updated" || frame.type == "member.removed") && frame.resource_id == self);

    observe(stats.activity, 1, now, ACTIVITY_HALF_LIFE);

    if (concerning) {
        observe(stats.relevance, 1, now, RELEVANCE_HALF_LIFE);
        stats.last_concerning = now;
    }

    stats.state_cursor = frame.cursor;

    if (Live& live = live_.at(origin); now - live.saved_at >= SAVE_INTERVAL) {
        live.saved_at = now;
        save_poll_stats(origin);
    }

    if (reloads_state(frame.type)) {
        load_guild(origin);
        return;
    }

    if (frame.type.starts_with("member.")) {
        apply_member_event(origin, frame);
        return;
    }

    if (frame.type == "message.reactions_updated") {
        apply_reactions_event(origin, frame);
        return;
    }

    if (frame.type == "message.embeds_updated") {
        apply_embeds_event(origin, frame);
        return;
    }

    if (frame.type == "message.pinned" || frame.type == "message.unpinned") {
        apply_pins_event(origin, frame);
        return;
    }

    if (frame.type.starts_with("message.")) {
        apply_message_event(origin, frame);

        if (frame.type == "message.updated" || frame.type == "message.deleted") {
            apply_pins_event(origin, frame);
        }

        // Also as it came, for notifications about channels that are not open.
        std::optional<Message> message = parse_message(frame.data.str);

        if (frame.type == "message.created" && message) {
            typing_stopped(origin, message->channel_id, message->author_member_id);
        }

        outbox_->push(GuildLiveEvent { origin,
            GuildNotice {
                .cursor = std::move(frame.cursor),
                .type = std::move(frame.type),
                .channel_id = std::move(frame.channel_id),
                .resource_id = std::move(frame.resource_id),
                .revision = frame.revision,
                .data = std::move(frame.data.str),
                .message = std::move(message),
            } });
    }
}

void Coordinator::apply_buffered(const std::string& origin)
{
    auto found = buffered_.find(origin);

    if (found == buffered_.end()) {
        return;
    }

    auto frames = std::move(found->second);
    buffered_.erase(found);

    for (auto& frame : frames) {
        // Applying can start another load, which buffers the rest again.
        if (!guilds_.contains(origin)) {
            return;
        }

        apply_event(origin, std::move(frame));
    }
}

void Coordinator::live_state_loaded(const std::string& origin, bool loaded)
{
    auto found = live_.find(origin);

    if (found == live_.end() || !found->second.awaiting_state || loading_.contains(origin)) {
        return;
    }

    if (!loaded) {
        found->second.awaiting_state = false;
        reconnect_later(origin, std::nullopt);
        return;
    }

    found->second.fresh_state = true;
    open_socket(origin);
}

GuildConnection Coordinator::connection(const std::string& origin) const
{
    // A failure stays visible while retrying, so the state does not flicker with each attempt.
    if (auto live = live_.find(origin); live != live_.end()) {
        if (live->second.ready) {
            return GuildConnection::CONNECTED;
        }

        return live->second.failures > 0 ? GuildConnection::DISCONNECTED : GuildConnection::PENDING;
    }

    auto poll = polls_.find(origin);

    if (poll == polls_.end()) {
        return GuildConnection::PENDING;
    }

    if (poll->second.failures > 0) {
        return GuildConnection::DISCONNECTED;
    }

    return poll->second.answered ? GuildConnection::CONNECTED : GuildConnection::PENDING;
}

void Coordinator::update_connections()
{
    std::erase_if(connections_, [&](const auto& entry) { return !guilds_.contains(entry.first); });

    for (const auto& [origin, record] : guilds_) {
        GuildConnection now = connection(origin);
        auto [known, added] = connections_.try_emplace(origin, now);

        if (added || known->second != now) {
            known->second = now;
            outbox_->push(GuildConnectionChanged { origin, now });
        }
    }
}

void Coordinator::on_stop()
{
    run_state_saves(true);
    say_goodbye();
    close_media();

    // Each socket's thread is joined here, while what its sink uses still exists.
    live_.clear();

    if (room_) {
        room_->leave();
        room_.reset();
    }

    video_->detach();
    app_audio_.reset();
    media_.reset();
}

} // namespace binguschat::core::detail
