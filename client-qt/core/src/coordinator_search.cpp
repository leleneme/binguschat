// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

// Message search (client spec §6, messages): one page of results per request, never kept.

#include "coordinator.hpp"

#include "validation.hpp"

#include <algorithm>
#include <chrono>
#include <format>
#include <ranges>
#include <string_view>
#include <utility>

namespace binguschat::core::detail {

namespace {

    constexpr std::size_t MAX_TEXT_CHARACTERS = 200;
    constexpr std::size_t MAX_IDS = 10;

    Failure invalid(std::string message)
    {
        return Failure { .kind = FailureKind::INVALID_INPUT, .code = "invalid_input", .message = std::move(message) };
    }

    std::size_t characters(std::string_view text)
    {
        return static_cast<std::size_t>(std::ranges::count_if(text, [](char c) { return (static_cast<unsigned char>(c) & 0xC0) != 0x80; }));
    }

    bool valid_ids(const std::vector<std::string>& ids)
    {
        return ids.size() <= MAX_IDS && std::ranges::all_of(ids, is_uuid);
    }

    std::string iso(WallTime time)
    {
        return std::format("{:%FT%TZ}", std::chrono::floor<std::chrono::seconds>(time));
    }

} // namespace

void Coordinator::handle_search(SearchMessages&& command)
{
    auto refuse = [&](std::string message) { outbox_->push(MessagesFailed { command.request, command.origin, invalid(std::move(message)) }); };

    if (!guilds_.contains(command.origin)) {
        refuse("not a member of that guild");
        return;
    }

    if (characters(command.text) > MAX_TEXT_CHARACTERS) {
        refuse(std::format("a search is at most {} characters", MAX_TEXT_CHARACTERS));
        return;
    }

    if (!valid_ids(command.author_ids) || !valid_ids(command.channel_ids) || !valid_ids(command.mentions)) {
        refuse("a search takes at most 10 valid IDs of each kind");
        return;
    }

    if (command.before && !is_cursor(*command.before)) {
        refuse("not a valid cursor");
        return;
    }

    net::guild_api::SearchQuery query {
        .text = std::move(command.text),
        .author_ids = std::move(command.author_ids),
        .channel_ids = std::move(command.channel_ids),
        .mentions = std::move(command.mentions),
        .has = std::nullopt,
        .from = std::nullopt,
        .until = std::nullopt,
        .before = std::move(command.before),
    };

    if (command.has) {
        query.has = *command.has == SearchHas::IMAGE ? "image" : "attachment";
    }

    if (command.from) {
        query.from = iso(*command.from);
    }

    if (command.until) {
        query.until = iso(*command.until);
    }

    flows_[command.request.value] = SearchFlow { .origin = command.origin };
    send_guild(command.request, command.origin, net::guild_api::search_messages(command.origin, query));
}

void Coordinator::advance(RequestId request, SearchFlow& flow, net::HttpResult&& result)
{
    auto page = net::decode_response<std::vector<net::guild_api::MessageData>>(std::move(result));

    if (!page) {
        fail(request, failure_from(page.error()));
        return;
    }

    std::vector<Message> messages;
    messages.reserve(page->size());

    for (auto& data : *page) {
        auto message = to_message(std::move(data));

        if (!message) {
            fail(request, std::move(message.error()));
            return;
        }

        messages.push_back(std::move(*message));
    }

    std::string origin = std::move(flow.origin);
    flows_.erase(request.value);

    bool more = messages.size() >= static_cast<std::size_t>(net::guild_api::SEARCH_PAGE_SIZE);
    outbox_->push(MessagesFound { request, std::move(origin), std::move(messages), more });
}

} // namespace binguschat::core::detail
