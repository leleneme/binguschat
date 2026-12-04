// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

// Session upkeep: the coordinator's timers for guild and ID sessions (client spec §6, ID spec §7).

#include "coordinator.hpp"

#include "backoff.hpp"
#include "cache.hpp"
#include "net/timestamp.hpp"

#include <algorithm>
#include <array>
#include <vector>

namespace binguschat::core::detail {

namespace {

    using namespace std::chrono_literals;
    using std::chrono::days;
    using std::chrono::hours;
    using std::chrono::milliseconds;
    using std::chrono::minutes;

    // Revalidate this long before the 30-day freshness deadline (so around day 20), spread over a
    // window so a guild's members do not all revalidate at once.
    constexpr days REVALIDATE_EARLY { 10 };
    constexpr milliseconds REVALIDATE_JITTER = hours { 12 };

    // Never revalidate twice within this, unless the guild says it is due. Guards against a short
    // freshness window or a client clock running far ahead, which would otherwise make revalidation
    // look due again right after it succeeded.
    constexpr milliseconds MIN_REVALIDATE_INTERVAL = days { 1 };

    // Renew inactivity about once a day while the client runs.
    constexpr milliseconds RENEW_INTERVAL = days { 1 };

    // How long after its hard deadline a guild still accepts a session for recovery revalidation.
    constexpr days RECOVERY_WINDOW { 7 };

    // Refresh the ID session about once a day; the server keeps it alive for 30 days of inactivity.
    constexpr milliseconds KEEP_ALIVE_INTERVAL = days { 1 };
    constexpr milliseconds KEEP_ALIVE_JITTER = hours { 1 };

    // Refreshing on request (when the window is activated) waits at least this long after the last one.
    constexpr milliseconds MIN_ACCOUNT_REFRESH_INTERVAL = minutes { 5 };

    // Retries back off from one minute to one hour.
    constexpr milliseconds RETRY_MIN = minutes { 1 };
    constexpr milliseconds RETRY_MAX = hours { 1 };
    constexpr Backoff RETRY_BACKOFF { RETRY_MIN, RETRY_MAX, 6 };

    // The coordinator re-plans at least this often, so a changed system clock is noticed.
    constexpr milliseconds MAX_TIMER_WAIT = hours { 1 };

    // Guild answers after which a session is gone for good: revoked or expired on the server,
    // banned, a different identity, or an issuer the guild no longer trusts.
    constexpr std::array LOST_SESSION_CODES = {
        std::string_view { "invalid_session" },
        std::string_view { "member_banned" },
        std::string_view { "identity_mismatch" },
        std::string_view { "stale_security_generation" },
        std::string_view { "issuer_not_trusted" },
    };

    bool is_server_code(const Failure& failure, std::string_view code)
    {
        return failure.kind == FailureKind::SERVER && failure.code == code;
    }

    bool loses_session(const Failure& failure)
    {
        return failure.kind == FailureKind::SERVER && std::ranges::find(LOST_SESSION_CODES, failure.code) != LOST_SESSION_CODES.end();
    }

} // namespace

WallTime Coordinator::wall_now() const
{
    if (wall_clock_) {
        return wall_clock_();
    }

    return std::chrono::time_point_cast<milliseconds>(std::chrono::system_clock::now());
}

std::optional<Deadline> Coordinator::next_deadline()
{
    std::optional<WallTime> earliest;

    auto consider = [&](WallTime time) {
        if (!earliest || time < *earliest) {
            earliest = time;
        }
    };

    for (const auto& [origin, upkeep] : upkeep_) {
        if (!upkeep.in_flight) {
            consider(upkeep.next_attempt);
        }
    }

    for (const auto& [origin, poll] : polls_) {
        if (!poll.in_flight && !live_.contains(origin)) {
            consider(poll.next_attempt);
        }
    }

    if (auto live = next_live_deadline()) {
        consider(*live);
    }

    for (const auto& [origin, when] : unsaved_states_) {
        consider(when);
    }

    if (auto unsent = unsent_.next_deadline()) {
        consider(*unsent);
    }

    if (cache_directory_) {
        consider(next_cache_sweep_);
    }

    if (id_session_ && !keep_alive_.in_flight) {
        consider(keep_alive_.next_attempt);
        consider(id_session_->expires_at);
    }

    if (voice_self_retry_at_) {
        consider(*voice_self_retry_at_);
    }

    consider_presence(consider);
    consider_typing(consider);

    if (!earliest) {
        return std::nullopt;
    }

    auto wait = std::min<milliseconds>(*earliest - wall_now(), MAX_TIMER_WAIT);

    // Something is already due: answer with a time surely in the past, because the actor compares
    // against a "now" it read before asking.
    if (wait <= milliseconds { 0 }) {
        return Deadline { };
    }

    return Clock::now() + wait;
}

void Coordinator::on_deadline(Deadline)
{
    run_upkeep();
    run_live();
    run_polls();
    run_unsent();
    run_voice();
    run_presence();
    run_typing();
    run_cache_sweep();
    run_state_saves(false);
    update_connections();
}

void Coordinator::run_cache_sweep()
{
    if (!cache_directory_ || wall_now() < next_cache_sweep_) {
        return;
    }

    next_cache_sweep_ = wall_now() + CACHE_SWEEP_INTERVAL;

    std::optional<std::filesystem::path> keep;

    if (id_session_) {
        keep = avatar_path(*cache_directory_, id_session_->account);
    }

    save(storage::SweepCache { std::move(keep) });
}

void Coordinator::run_upkeep()
{
    check_keep_alive();

    // Collected first: checking may remove guilds.
    std::vector<std::string> origins;
    origins.reserve(guilds_.size());

    for (const auto& [origin, record] : guilds_) {
        origins.push_back(origin);
    }

    for (const auto& origin : origins) {
        check_guild(origin);
    }
}

void Coordinator::schedule(const std::string& origin, bool renew_now)
{
    auto record = guilds_.find(origin);

    if (record == guilds_.end()) {
        return;
    }

    const Guild& guild = record->second.guild;
    Upkeep& upkeep = upkeep_[origin];
    WallTime now = wall_now();

    upkeep.revalidate_from = guild.identity_revalidate_at - REVALIDATE_EARLY + jitter(REVALIDATE_JITTER);

    if (upkeep.revalidated_at) {
        upkeep.revalidate_from = std::max(upkeep.revalidate_from, *upkeep.revalidated_at + MIN_REVALIDATE_INTERVAL);
    }

    // Renew daily, but never let more than half of the remaining inactivity window pass.
    WallTime renew_at = renew_now ? now : std::min(now + RENEW_INTERVAL, now + (guild.idle_expires_at - now) / 2);
    upkeep.next_attempt = guild.revalidation_due ? now : std::min(renew_at, upkeep.revalidate_from);
}

void Coordinator::check_guild(const std::string& origin)
{
    auto found = guilds_.find(origin);

    if (found == guilds_.end()) {
        return;
    }

    const Guild& guild = found->second.guild;
    Upkeep& upkeep = upkeep_[origin];
    WallTime now = wall_now();

    if (upkeep.in_flight) {
        return;
    }

    if (now >= guild.idle_expires_at) {
        lose_guild(origin, Failure { FailureKind::EXPIRED, "session_expired", "the guild session expired from inactivity" });
        return;
    }

    if (now >= guild.identity_hard_expires_at + RECOVERY_WINDOW) {
        lose_guild(origin, Failure { FailureKind::EXPIRED, "identity_expired", "the guild session was not revalidated in time" });
        return;
    }

    if (now < upkeep.next_attempt) {
        return;
    }

    bool revalidate = guild.revalidation_due || now >= upkeep.revalidate_from;

    if (!revalidate) {
        start_upkeep(origin, UpkeepFlow::Step::RENEW);
        return;
    }

    // Revalidation needs a proof from the ID server. Signing in again resumes it.
    if (!id_session_) {
        upkeep.next_attempt = now + RETRY_MAX;
        return;
    }

    start_upkeep(origin, UpkeepFlow::Step::CHALLENGE);
}

void Coordinator::start_upkeep(const std::string& origin, UpkeepFlow::Step step)
{
    RequestId request = internal_request();

    upkeep_[origin].in_flight = true;
    flows_[request.value] = UpkeepFlow { .step = step, .origin = origin };

    if (step == UpkeepFlow::Step::RENEW) {
        send_guild(request, origin, net::guild_api::renew_session(origin));
    } else {
        send(request, net::guild_api::create_challenge(origin));
    }
}

void Coordinator::advance(RequestId request, UpkeepFlow& flow, net::HttpResult&& result)
{
    switch (flow.step) {
    case UpkeepFlow::Step::RENEW:
    case UpkeepFlow::Step::REVALIDATE: {
        auto session = net::decode_response<net::guild_api::Session>(std::move(result));

        if (!session) {
            fail(request, failure_from(session.error()));
            return;
        }

        UpkeepFlow done = std::move(flow);
        flows_.erase(request.value);
        apply_session(done, std::move(*session));
        return;
    }

    case UpkeepFlow::Step::CHALLENGE: {
        auto challenge = net::decode_response<net::guild_api::Challenge>(std::move(result));

        if (!challenge) {
            fail(request, failure_from(challenge.error()));
            return;
        }

        if (!id_session_) {
            fail(request, Failure { FailureKind::NOT_SIGNED_IN, "not_signed_in", "revalidation needs an ID session" });
            return;
        }

        // As when joining: the proof's audience is the canonical origin we talk to.
        flow.step = UpkeepFlow::Step::PROOF;
        flow.id_token = id_session_->token;
        send(request, net::id_api::guild_admission(id_session_->account.issuer, id_session_->token, { .guild = flow.origin, .challenge = std::move(challenge->challenge) }));
        return;
    }

    case UpkeepFlow::Step::PROOF: {
        auto admission = net::decode_response<net::id_api::AdmissionResponse>(std::move(result));

        if (!admission) {
            fail(request, failure_from(admission.error()));
            return;
        }

        flow.step = UpkeepFlow::Step::REVALIDATE;
        send_guild(request, flow.origin, net::guild_api::revalidate_session(flow.origin, { .proof = std::move(admission->proof) }));
        return;
    }
    }
}

void Coordinator::apply_session(const UpkeepFlow& flow, net::guild_api::Session&& session)
{
    auto found = guilds_.find(flow.origin);

    // Lost or replaced while the request was in flight.
    if (found == guilds_.end()) {
        return;
    }

    auto idle = net::parse_timestamp(session.idle_expires_at);
    auto revalidate = net::parse_timestamp(session.identity_revalidate_at);
    auto hard = net::parse_timestamp(session.identity_hard_expires_at);

    if (!idle || !revalidate || !hard) {
        upkeep_failed(flow, Failure { FailureKind::PROTOCOL, "unexpected_response", "invalid session deadlines" });
        return;
    }

    storage::GuildRecord& record = found->second;

    // A higher security generation replaced the session: the old secret no longer works.
    if (session.token) {
        record.token = std::move(*session.token);
    }

    record.session_id = std::move(session.session_id);
    record.guild.idle_expires_at = *idle;
    record.guild.identity_revalidate_at = *revalidate;
    record.guild.identity_hard_expires_at = *hard;
    // A renewal does not settle revalidation: keep a due flag the response header already set.
    // A revalidation's own answer is authoritative.
    bool still_due = flow.step == UpkeepFlow::Step::RENEW && record.guild.revalidation_due;
    record.guild.revalidation_due = session.revalidation_due || still_due;

    save(storage::SaveGuild { record });

    Upkeep& upkeep = upkeep_[flow.origin];
    upkeep.in_flight = false;
    upkeep.failures = 0;

    if (flow.step == UpkeepFlow::Step::REVALIDATE) {
        upkeep.revalidated_at = wall_now();
    }

    // Scheduled before telling the UI, so the schedule is settled by the time anyone reacts.
    schedule(flow.origin, false);
    outbox_->push(GuildUpdated { record.guild });
}

void Coordinator::upkeep_failed(const UpkeepFlow& flow, const Failure& failure)
{
    auto found = upkeep_.find(flow.origin);

    if (found == upkeep_.end()) {
        return;
    }

    Upkeep& upkeep = found->second;
    upkeep.in_flight = false;

    // The ID server rejected the ID session while getting a proof: that session is gone, the guild
    // session is not.
    if (flow.step == UpkeepFlow::Step::PROOF) {
        if (is_server_code(failure, "invalid_session") && current_id_token(flow.id_token)) {
            sign_out(failure);
        }

        upkeep.next_attempt = retry_at(++upkeep.failures, failure);
        return;
    }

    if (loses_session(failure)) {
        lose_guild(flow.origin, failure);
        return;
    }

    // Renewal refused past the freshness deadline: the guild-call path already asked for a
    // revalidation, which goes next.
    if (is_server_code(failure, "identity_revalidation_required")) {
        return;
    }

    upkeep.next_attempt = retry_at(++upkeep.failures, failure);
}

void Coordinator::check_keep_alive()
{
    if (!id_session_ || keep_alive_.in_flight) {
        return;
    }

    WallTime now = wall_now();

    if (now >= id_session_->expires_at) {
        sign_out(Failure { FailureKind::EXPIRED, "session_expired", "the ID session expired" });
        return;
    }

    if (now < keep_alive_.next_attempt) {
        return;
    }

    RequestId request = internal_request();
    keep_alive_.in_flight = true;
    flows_[request.value] = KeepAliveFlow { id_session_->token };
    send(request, net::id_api::me(id_session_->account.issuer, id_session_->token));
}

void Coordinator::advance(RequestId request, KeepAliveFlow& flow, net::HttpResult&& result)
{
    auto me = net::decode_response<net::id_api::MeResponse>(std::move(result));

    if (!me) {
        fail(request, failure_from(me.error()));
        return;
    }

    bool current = current_id_token(flow.id_token);
    flows_.erase(request.value);

    // Signed out or in again meanwhile: this answer is about a session we no longer hold, whose
    // keep-alive was reset.
    if (!current) {
        return;
    }

    keep_alive_.in_flight = false;
    auto expires_at = net::parse_timestamp(me->expires_at);

    if (!expires_at) {
        keep_alive_.next_attempt = wall_now() + RETRY_MAX;
        return;
    }

    id_session_->expires_at = *expires_at;
    apply_me(std::move(*me));

    keep_alive_.failures = 0;
    keep_alive_.refreshed_at = wall_now();
    keep_alive_.next_attempt = wall_now() + KEEP_ALIVE_INTERVAL + jitter(KEEP_ALIVE_JITTER);
}

void Coordinator::handle_refresh_account(RefreshAccount&&)
{
    if (!id_session_ || keep_alive_.in_flight) {
        return;
    }

    WallTime now = wall_now();

    if (keep_alive_.refreshed_at && now < *keep_alive_.refreshed_at + MIN_ACCOUNT_REFRESH_INTERVAL) {
        return;
    }

    keep_alive_.next_attempt = std::min(keep_alive_.next_attempt, now);
    check_keep_alive();
}

void Coordinator::keep_alive_failed(const KeepAliveFlow& flow, const Failure& failure)
{
    if (!current_id_token(flow.id_token)) {
        return;
    }

    keep_alive_.in_flight = false;

    if (is_server_code(failure, "invalid_session")) {
        sign_out(failure);
        return;
    }

    keep_alive_.next_attempt = retry_at(++keep_alive_.failures, failure);
}

void Coordinator::lose_guild(const std::string& origin, Failure reason)
{
    // The guild-call path and an upkeep flow may both report the same loss.
    if (!guilds_.contains(origin)) {
        return;
    }

    forget_guild(origin, reason, GuildSessionLost { origin, reason });
}

void Coordinator::forget_guild(const std::string& origin, Failure reason, Event announcement)
{
    end_voice_in(origin, "guild_session_ended");
    drop_voice_states(origin);
    drop_presences(origin);
    drop_typing(origin);
    presence_reports_.erase(origin);

    // Whatever the old session still has in flight must not act on a later one for this origin.
    std::vector<RequestId> abandoned;

    for (const auto& [request, request_origin] : guild_requests_) {
        if (request_origin == origin) {
            abandoned.push_back(RequestId { request });
        }
    }

    for (RequestId request : abandoned) {
        cancel_transfer(request.value);
    }

    guilds_.erase(origin);
    upkeep_.erase(origin);
    polls_.erase(origin);
    live_.erase(origin);
    buffered_.erase(origin);
    std::erase_if(windows_, [&](const auto& entry) { return entry.first.origin == origin; });
    states_.erase(origin);
    unsaved_states_.erase(origin);
    reload_.erase(origin);
    save(storage::RemoveGuild { origin });
    outbox_->push(std::move(announcement));

    for (RequestId request : abandoned) {
        fail(request, reason);
    }
}

void Coordinator::revalidate_soon(const std::string& origin)
{
    auto found = guilds_.find(origin);

    if (found == guilds_.end() || found->second.guild.revalidation_due) {
        return;
    }

    found->second.guild.revalidation_due = true;
    save(storage::SaveGuild { found->second });

    if (auto upkeep = upkeep_.find(origin); upkeep != upkeep_.end() && !upkeep->second.in_flight) {
        upkeep->second.next_attempt = wall_now();
    }
}

void Coordinator::check_profile(const std::string& origin)
{
    auto state = states_.find(origin);
    auto upkeep = upkeep_.find(origin);

    if (!id_session_ || state == states_.end() || !state->second || upkeep == upkeep_.end()) {
        return;
    }

    const Account& account = id_session_->account;
    const Member& self = state->second->self;

    // Guilds keep the profile from the last proof they verified; a newer one reaches them by revalidating.
    if (self.issuer != account.issuer || self.subject != account.id || self.profile_version >= account.profile_version
        || upkeep->second.profile_requested >= account.profile_version) {
        return;
    }

    upkeep->second.profile_requested = account.profile_version;
    revalidate_soon(origin);
}

void Coordinator::check_profiles()
{
    for (const auto& [origin, state] : states_) {
        check_profile(origin);
    }
}

void Coordinator::sign_out(Failure reason)
{
    if (!id_session_) {
        return;
    }

    id_session_.reset();
    keep_alive_ = { };
    save(storage::ClearIdSession { });
    outbox_->push(SignedOut { std::move(reason) });
}

void Coordinator::signed_in()
{
    WallTime now = wall_now();

    // Sign-in just proved the session; refresh it a day from now.
    keep_alive_ = KeepAlive { .next_attempt = now + KEEP_ALIVE_INTERVAL, .refreshed_at = now, .failures = 0, .in_flight = false };

    // Revalidations that were waiting for an ID session can go now. Renewals keep their schedule.
    for (auto& [origin, upkeep] : upkeep_) {
        auto record = guilds_.find(origin);

        if (record == guilds_.end()) {
            continue;
        }

        const Guild& guild = record->second.guild;
        bool revalidate = guild.revalidation_due || now >= upkeep.revalidate_from;

        if (revalidate && !upkeep.in_flight) {
            upkeep.next_attempt = std::min(upkeep.next_attempt, now);
        }
    }
}

WallTime Coordinator::retry_at(int failures, const Failure& failure)
{
    // 1, 2, 4 ... minutes up to an hour, each shortened by up to a fifth so retries spread out, but
    // never sooner than the server's Retry-After.
    milliseconds delay = RETRY_BACKOFF.delay(failures - 1);
    milliseconds wait = delay - jitter(delay / 5);

    if (failure.retry_after) {
        wait = std::max<milliseconds>(wait, *failure.retry_after);
    }

    return wall_now() + wait;
}

std::chrono::milliseconds Coordinator::jitter(milliseconds limit)
{
    if (limit <= milliseconds { 0 }) {
        return milliseconds { 0 };
    }

    std::uniform_int_distribution<milliseconds::rep> distribution { 0, limit.count() - 1 };
    return milliseconds { distribution(random_) };
}

bool Coordinator::current_id_token(const std::string& token) const
{
    return id_session_ && id_session_->token == token;
}

RequestId Coordinator::internal_request() noexcept
{
    return RequestId { next_internal_++ };
}

} // namespace binguschat::core::detail
