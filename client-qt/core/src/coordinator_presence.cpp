// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

// Presence (client spec §6, presence): the user's status reported to every guild, and who is online
// in the active ones.

#include "coordinator.hpp"

#include "validation.hpp"

#include <algorithm>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <utility>

namespace binguschat::core::detail {

namespace {

    using namespace std::chrono_literals;

    // A report holds for the lease the guild returns; it is renewed halfway through.
    constexpr std::chrono::seconds MIN_RENEWAL = 30s;
    constexpr std::chrono::seconds MAX_RENEWAL = 10min;

    constexpr std::chrono::seconds FIRST_RETRY = 30s;
    constexpr std::chrono::seconds MAX_RETRY = 30min;

    // How long quitting waits for the guilds to hear the user went offline.
    constexpr std::chrono::milliseconds GOODBYE_WAIT = 1500ms;

    std::string_view to_wire(PresenceStatus status)
    {
        switch (status) {
        case PresenceStatus::ONLINE:
            return "online";
        case PresenceStatus::IDLE:
            return "idle";
        case PresenceStatus::DO_NOT_DISTURB:
            return "dnd";
        case PresenceStatus::INVISIBLE:
            return "invisible";
        case PresenceStatus::OFFLINE:
            return "offline";
        }

        return "offline";
    }

    std::optional<PresenceStatus> from_wire(std::string_view status)
    {
        if (status == "online") {
            return PresenceStatus::ONLINE;
        }

        if (status == "idle") {
            return PresenceStatus::IDLE;
        }

        if (status == "dnd") {
            return PresenceStatus::DO_NOT_DISTURB;
        }

        if (status == "offline") {
            return PresenceStatus::OFFLINE;
        }

        return std::nullopt;
    }

    std::chrono::seconds retry_delay(int failures)
    {
        auto delay = FIRST_RETRY * (1 << std::min(failures - 1, 10));
        return std::min<std::chrono::seconds>(delay, MAX_RETRY);
    }

} // namespace

void Coordinator::handle_presence(SetPresence&& command)
{
    if (presence_ == command.status) {
        return;
    }

    presence_ = command.status;

    for (const auto& [origin, record] : guilds_) {
        report_presence(origin);
    }
}

void Coordinator::report_presence(const std::string& origin)
{
    if (!presence_ || !guilds_.contains(origin)) {
        return;
    }

    PresenceReport& report = presence_reports_[origin];

    // One report at a time, so the guild ends up with the last.
    if (report.in_flight) {
        report.dirty = true;
        return;
    }

    // A guild that was never told the user is around needs no goodbye.
    if (*presence_ == PresenceStatus::OFFLINE && (!report.reported || *report.reported == PresenceStatus::OFFLINE)) {
        report.reported = PresenceStatus::OFFLINE;
        report.next_attempt.reset();
        return;
    }

    RequestId request = internal_request();
    net::guild_api::PresenceBody body { .status = std::string { to_wire(*presence_) } };

    report.in_flight = true;
    report.dirty = false;
    flows_[request.value] = PresenceReportFlow { .origin = origin, .status = *presence_ };
    send_guild(request, origin, net::guild_api::report_presence(origin, body));
}

void Coordinator::advance(RequestId request, PresenceReportFlow& flow, net::HttpResult&& result)
{
    auto lease = net::decode_response<net::guild_api::PresenceLease>(std::move(result));

    if (!lease) {
        fail(request, failure_from(lease.error()));
        return;
    }

    PresenceReportFlow finished = flow;
    flows_.erase(request.value);

    auto found = presence_reports_.find(finished.origin);

    if (found == presence_reports_.end()) {
        return;
    }

    PresenceReport& report = found->second;
    report.in_flight = false;
    report.failures = 0;
    report.reported = finished.status;

    if (finished.status == PresenceStatus::OFFLINE) {
        report.next_attempt.reset();
    } else {
        auto renewal = std::clamp<std::chrono::seconds>(std::chrono::seconds { lease->lease_seconds / 2 }, MIN_RENEWAL, MAX_RENEWAL);
        report.next_attempt = wall_now() + renewal;
    }

    if (report.dirty || presence_ != finished.status) {
        report_presence(finished.origin);
    }
}

void Coordinator::presence_report_failed(const PresenceReportFlow& flow)
{
    auto found = presence_reports_.find(flow.origin);

    if (found == presence_reports_.end()) {
        return;
    }

    PresenceReport& report = found->second;
    report.in_flight = false;
    report.dirty = false;
    ++report.failures;
    report.next_attempt = wall_now() + retry_delay(report.failures);
}

void Coordinator::run_presence()
{
    if (!presence_) {
        return;
    }

    WallTime now = wall_now();

    // Collected first: reporting may lose a guild.
    std::vector<std::string> due;

    for (const auto& [origin, record] : guilds_) {
        auto found = presence_reports_.find(origin);

        if (found == presence_reports_.end()) {
            due.push_back(origin);
        } else if (!found->second.in_flight && found->second.next_attempt && now >= *found->second.next_attempt) {
            due.push_back(origin);
        }
    }

    for (const auto& origin : due) {
        report_presence(origin);
    }
}

void Coordinator::consider_presence(const std::function<void(WallTime)>& consider)
{
    if (!presence_) {
        return;
    }

    for (const auto& [origin, record] : guilds_) {
        auto found = presence_reports_.find(origin);

        if (found == presence_reports_.end()) {
            consider(wall_now());
        } else if (!found->second.in_flight && found->second.next_attempt) {
            consider(*found->second.next_attempt);
        }
    }
}

void Coordinator::load_presences(const std::string& origin)
{
    if (!guilds_.contains(origin)) {
        return;
    }

    // What the running request answers may predate this reason to ask; ask again once it ends.
    if (presence_loading_.contains(origin)) {
        presence_reload_.insert(origin);
        return;
    }

    RequestId request = internal_request();

    presence_loading_.insert(origin);
    flows_[request.value] = PresencesFlow { .origin = origin };
    send_guild(request, origin, net::guild_api::presences(origin));
}

void Coordinator::advance(RequestId request, PresencesFlow& flow, net::HttpResult&& result)
{
    auto list = net::decode_response<std::vector<net::guild_api::PresenceData>>(std::move(result));

    if (!list) {
        fail(request, failure_from(list.error()));
        return;
    }

    std::unordered_map<std::string, PresenceStatus> presences;

    for (const auto& data : *list) {
        if (!is_uuid(data.member_id)) {
            fail(request, Failure { .kind = FailureKind::PROTOCOL, .code = "unexpected_response", .message = "a presence is malformed" });
            return;
        }

        // A status this client does not know yet is left out.
        if (auto status = from_wire(data.status); status && *status != PresenceStatus::OFFLINE) {
            presences[data.member_id] = *status;
        }
    }

    std::string origin = flow.origin;
    flows_.erase(request.value);
    finish_presences(origin, std::move(presences));
}

void Coordinator::finish_presences(const std::string& origin, std::optional<std::unordered_map<std::string, PresenceStatus>>&& presences)
{
    presence_loading_.erase(origin);

    // Deactivated meanwhile: nothing keeps this current any more.
    if (!live_.contains(origin)) {
        presence_buffered_.erase(origin);
        presence_reload_.erase(origin);
        return;
    }

    if (presence_reload_.erase(origin) > 0) {
        presence_buffered_.erase(origin);
        load_presences(origin);
        return;
    }

    auto buffered = presence_buffered_.extract(origin);

    if (!presences && !buffered) {
        return;
    }

    auto& current = presences_[origin];

    if (presences) {
        current = std::move(*presences);
    }

    // Frames that came while the list loaded go on top of it.
    if (buffered) {
        for (const auto& data : buffered.mapped()) {
            auto status = from_wire(data.status);

            if (!status) {
                continue;
            }

            if (*status == PresenceStatus::OFFLINE) {
                current.erase(data.member_id);
            } else {
                current[data.member_id] = *status;
            }
        }
    }

    publish_presences(origin);
}

bool Coordinator::apply_presence_frame(const std::string& origin, net::guild_api::PresenceData&& data)
{
    if (!is_uuid(data.member_id)) {
        return false;
    }

    auto status = from_wire(data.status);

    if (!status) {
        return true;
    }

    if (presence_loading_.contains(origin)) {
        presence_buffered_[origin].push_back(std::move(data));
        return true;
    }

    auto& current = presences_[origin];

    if (*status == PresenceStatus::OFFLINE) {
        current.erase(data.member_id);
    } else {
        current[data.member_id] = *status;
    }

    publish_presences(origin);
    return true;
}

void Coordinator::publish_presences(const std::string& origin)
{
    std::vector<MemberPresence> presences;

    for (const auto& [member_id, status] : presences_[origin]) {
        presences.push_back(MemberPresence { .member_id = member_id, .status = status });
    }

    outbox_->push(PresencesChanged { origin, std::move(presences) });
}

void Coordinator::drop_presences(const std::string& origin)
{
    auto found = presences_.find(origin);
    bool had_presences = found != presences_.end() && !found->second.empty();

    presences_.erase(origin);
    presence_buffered_.erase(origin);
    presence_loading_.erase(origin);
    presence_reload_.erase(origin);

    if (had_presences) {
        outbox_->push(PresencesChanged { origin, { } });
    }
}

void Coordinator::say_goodbye()
{
    struct Waiting {
        std::mutex mutex;
        std::condition_variable done;
        int remaining = 0;
    };

    auto waiting = std::make_shared<Waiting>();

    for (const auto& [origin, report] : presence_reports_) {
        auto guild = guilds_.find(origin);

        if (guild == guilds_.end() || !report.reported || *report.reported == PresenceStatus::OFFLINE) {
            continue;
        }

        net::HttpRequest request = net::guild_api::report_presence(origin, net::guild_api::PresenceBody { .status = "offline" });
        net::authorize(request, guild->second.token);

        {
            std::lock_guard lock { waiting->mutex };
            ++waiting->remaining;
        }

        auto started = http_->start(std::move(request), [waiting](net::HttpResult) {
            std::lock_guard lock { waiting->mutex };
            --waiting->remaining;
            waiting->done.notify_all();
        });

        if (!started) {
            std::lock_guard lock { waiting->mutex };
            --waiting->remaining;
        }
    }

    std::unique_lock lock { waiting->mutex };
    waiting->done.wait_for(lock, GOODBYE_WAIT, [&] { return waiting->remaining == 0; });
}

} // namespace binguschat::core::detail
