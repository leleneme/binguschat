// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

// Typing indicators (client spec §6, typing): telling guilds the user is typing, and who else is.

#include "coordinator.hpp"

#include "validation.hpp"

#include <algorithm>
#include <utility>

namespace binguschat::core::detail {

namespace {

    using namespace std::chrono_literals;

    // A frame says the member types for this long; they renew it while they keep typing.
    constexpr std::chrono::seconds TYPING_LASTS = 10s;
    constexpr std::chrono::seconds REPORT_EVERY = 8s;

} // namespace

void Coordinator::handle_typing(SendTyping&& command)
{
    if (!guilds_.contains(command.origin) || !is_uuid(command.channel_id)) {
        return;
    }

    WallTime now = wall_now();
    auto key = std::pair { command.origin, command.channel_id };

    if (auto last = typing_reported_.find(key); last != typing_reported_.end() && now - last->second < REPORT_EVERY) {
        return;
    }

    typing_reported_[key] = now;

    RequestId request = internal_request();
    flows_[request.value] = TypingFlow { };
    send_guild(request, command.origin, net::guild_api::typing(command.origin, command.channel_id));
}

void Coordinator::advance(RequestId request, TypingFlow&, net::HttpResult&&)
{
    flows_.erase(request.value);
}

void Coordinator::typing_sent(const std::string& origin, const std::string& channel_id)
{
    typing_reported_.erase(std::pair { origin, channel_id });
}

bool Coordinator::apply_typing_frame(const std::string& origin, net::guild_api::TypingData&& data)
{
    if (!is_uuid(data.channel_id) || !is_uuid(data.member_id)) {
        return false;
    }

    auto record = guilds_.find(origin);

    if (record == guilds_.end()) {
        return false;
    }

    // The guild does not send the user's own typing back, but another session of theirs may.
    if (data.member_id == record->second.guild.member_id) {
        return true;
    }

    auto& typists = typing_[origin][data.channel_id];
    WallTime expires = wall_now() + TYPING_LASTS;

    if (auto found = std::ranges::find(typists, data.member_id, &Typist::member_id); found != typists.end()) {
        found->expires = expires;
        return true;
    }

    typists.push_back(Typist { .member_id = std::move(data.member_id), .expires = expires });
    publish_typing(origin, data.channel_id);
    return true;
}

void Coordinator::typing_stopped(const std::string& origin, const std::string& channel_id, const std::string& member_id)
{
    auto guild = typing_.find(origin);

    if (guild == typing_.end()) {
        return;
    }

    auto channel = guild->second.find(channel_id);

    if (channel == guild->second.end() || std::erase_if(channel->second, [&](const Typist& typist) { return typist.member_id == member_id; }) == 0) {
        return;
    }

    publish_typing(origin, channel_id);
}

void Coordinator::run_typing()
{
    WallTime now = wall_now();
    std::vector<std::pair<std::string, std::string>> changed;

    for (auto& [origin, channels] : typing_) {
        for (auto& [channel_id, typists] : channels) {
            if (std::erase_if(typists, [&](const Typist& typist) { return typist.expires <= now; }) > 0) {
                changed.emplace_back(origin, channel_id);
            }
        }
    }

    for (const auto& [origin, channel_id] : changed) {
        publish_typing(origin, channel_id);
    }

    std::erase_if(typing_reported_, [&](const auto& entry) { return now - entry.second >= REPORT_EVERY; });
}

void Coordinator::consider_typing(const std::function<void(WallTime)>& consider) const
{
    for (const auto& [origin, channels] : typing_) {
        for (const auto& [channel_id, typists] : channels) {
            for (const Typist& typist : typists) {
                consider(typist.expires);
            }
        }
    }
}

void Coordinator::publish_typing(const std::string& origin, const std::string& channel_id)
{
    auto& channels = typing_[origin];
    auto& typists = channels[channel_id];

    std::vector<std::string> member_ids;

    for (const Typist& typist : typists) {
        member_ids.push_back(typist.member_id);
    }

    if (typists.empty()) {
        channels.erase(channel_id);
    }

    if (channels.empty()) {
        typing_.erase(origin);
    }

    outbox_->push(TypingChanged { origin, channel_id, std::move(member_ids) });
}

void Coordinator::drop_typing(const std::string& origin)
{
    auto found = typing_.extract(origin);

    std::erase_if(typing_reported_, [&](const auto& entry) { return entry.first.first == origin; });

    if (!found) {
        return;
    }

    for (const auto& [channel_id, typists] : found.mapped()) {
        if (!typists.empty()) {
            outbox_->push(TypingChanged { origin, channel_id, { } });
        }
    }
}

} // namespace binguschat::core::detail
