// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

// Users' public profiles, asked of their own ID servers (client spec §9, profiles).

#include "coordinator.hpp"

#include "validation.hpp"

#include <chrono>

namespace binguschat::core::detail {

namespace {

    using namespace std::chrono_literals;

    constexpr std::chrono::seconds PROFILE_LIFETIME = 60s;

    Failure invalid(std::string message)
    {
        return Failure { .kind = FailureKind::INVALID_INPUT, .code = "invalid_input", .message = std::move(message) };
    }

    Failure unexpected(std::string message)
    {
        return Failure { .kind = FailureKind::PROTOCOL, .code = "unexpected_response", .message = std::move(message) };
    }

} // namespace

void Coordinator::handle_fetch_profile(FetchProfile&& command)
{
    auto refuse = [&](std::string message) {
        outbox_->push(ProfileFetchFailed { command.request, command.issuer, command.subject, invalid(std::move(message)) });
    };

    if (!net::is_canonical_origin(command.issuer, policy_)) {
        refuse("not the origin of an ID server");
        return;
    }

    if (!is_uuid(command.subject)) {
        refuse("not a valid ID");
        return;
    }

    ProfileKey key { command.issuer, command.subject };
    WallTime now = wall_now();

    if (auto cached = profiles_.find(key); cached != profiles_.end()) {
        if (now < cached->second.expires_at) {
            outbox_->push(ProfileFetched { command.request, command.issuer, command.subject, cached->second.profile });
            return;
        }

        profiles_.erase(cached);
    }

    auto& waiting = profile_waiting_[key];
    waiting.push_back(command.request);

    if (waiting.size() > 1) {
        return;
    }

    RequestId request = internal_request();
    flows_[request.value] = ProfileFlow { command.issuer, command.subject };
    send(request, net::id_api::public_profile(command.issuer, command.subject));
}

void Coordinator::advance(RequestId request, ProfileFlow& flow, net::HttpResult&& result)
{
    ProfileKey key { flow.issuer, flow.subject };
    auto answer = net::decode_response<net::id_api::PublicProfileResponse>(std::move(result));

    if (!answer) {
        fail(request, failure_from(answer.error()));
        return;
    }

    flows_.erase(request.value);

    if (answer->issuer != key.first || answer->id != key.second) {
        profile_finished(key, std::unexpected { unexpected("the profile is about another account") });
        return;
    }

    PublicProfile profile {
        .username = std::move(answer->username),
        .display_name = std::move(answer->display_name),
        .bio = std::move(answer->bio),
        .avatar = std::move(answer->avatar),
        .profile_version = answer->profile_version,
    };

    if (profile.avatar && !is_issuer_avatar(key.first, *profile.avatar)) {
        profile.avatar.reset();
    }

    profile_finished(key, std::move(profile));
}

void Coordinator::profile_finished(const ProfileKey& key, std::expected<PublicProfile, Failure> outcome)
{
    WallTime now = wall_now();

    if (outcome) {
        std::erase_if(profiles_, [&](const auto& entry) { return entry.second.expires_at <= now; });
        profiles_[key] = CachedProfile { *outcome, now + PROFILE_LIFETIME };
    }

    auto waiting = profile_waiting_.extract(key);

    if (!waiting) {
        return;
    }

    for (RequestId request : waiting.mapped()) {
        if (outcome) {
            outbox_->push(ProfileFetched { request, key.first, key.second, *outcome });
        } else {
            outbox_->push(ProfileFetchFailed { request, key.first, key.second, outcome.error() });
        }
    }
}

} // namespace binguschat::core::detail
