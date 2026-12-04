// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

// Pinned messages (client spec §6, pins): fetched a page at a time when the user looks, never kept.

#include "coordinator.hpp"

#include "net/json.hpp"
#include "net/timestamp.hpp"
#include "validation.hpp"

#include <algorithm>
#include <format>
#include <utility>

namespace binguschat::core::detail {

namespace {

    Failure invalid(std::string message)
    {
        return Failure { .kind = FailureKind::INVALID_INPUT, .code = "invalid_input", .message = std::move(message) };
    }

    std::expected<Pin, Failure> to_pin(net::guild_api::PinData&& data)
    {
        auto pinned_at = net::parse_timestamp(data.pinned_at);

        if (!is_cursor(data.cursor) || !is_uuid(data.pinned_by_member_id) || !pinned_at) {
            return std::unexpected { Failure { .kind = FailureKind::PROTOCOL, .code = "unexpected_response", .message = "a malformed pin" } };
        }

        auto message = to_message(std::move(data.message));

        if (!message) {
            return std::unexpected { std::move(message.error()) };
        }

        return Pin { .cursor = std::move(data.cursor), .pinned_by_member_id = std::move(data.pinned_by_member_id), .pinned_at = *pinned_at,
            .message = std::move(*message) };
    }

} // namespace

void Coordinator::handle_pin(PinMessage&& command)
{
    if (!guilds_.contains(command.origin) || !is_uuid(command.channel_id) || !is_uuid(command.message_id)) {
        outbox_->push(MessageActionFailed { command.request, invalid("pinning needs a guild session and a message") });
        return;
    }

    auto request = net::guild_api::pin(command.origin, command.channel_id, command.message_id, command.pin);
    flows_[command.request.value] = PinFlow { .origin = command.origin, .channel_id = std::move(command.channel_id),
        .message_id = std::move(command.message_id), .pin = command.pin };
    send_guild(command.request, command.origin, std::move(request));
}

void Coordinator::advance(RequestId request, PinFlow& flow, net::HttpResult&& result)
{
    auto done = net::decode_response<net::NoContent>(std::move(result));

    if (!done) {
        fail(request, failure_from(done.error()));
        return;
    }

    // The event says so too, but only while the guild is active.
    PinFlow pinned = std::move(flow);
    flows_.erase(request.value);
    show_pinned(pinned.origin, pinned.channel_id, pinned.message_id, pinned.pin);

    outbox_->push(MessageActionDone { request });
}

void Coordinator::handle_list_pins(ListPins&& command)
{
    if (!guilds_.contains(command.origin) || !is_uuid(command.channel_id) || (command.before && !is_cursor(*command.before))) {
        outbox_->push(PinsFailed { command.request, command.origin, command.channel_id, invalid("listing pins needs a guild session and a channel") });
        return;
    }

    auto request = net::guild_api::pins(command.origin, command.channel_id, command.before);
    flows_[command.request.value] = PinListFlow { .origin = command.origin, .channel_id = std::move(command.channel_id) };
    send_guild(command.request, command.origin, std::move(request));
}

void Coordinator::advance(RequestId request, PinListFlow& flow, net::HttpResult&& result)
{
    auto page = net::decode_response<std::vector<net::guild_api::PinData>>(std::move(result));

    if (!page) {
        fail(request, failure_from(page.error()));
        return;
    }

    std::vector<Pin> pins;
    pins.reserve(page->size());

    for (auto& data : *page) {
        auto pin = to_pin(std::move(data));

        if (!pin) {
            fail(request, std::move(pin.error()));
            return;
        }

        pins.push_back(std::move(*pin));
    }

    PinListFlow done = std::move(flow);
    flows_.erase(request.value);

    bool more = pins.size() >= static_cast<std::size_t>(net::guild_api::PIN_PAGE_SIZE);
    outbox_->push(PinsListed { request, std::move(done.origin), std::move(done.channel_id), std::move(pins), more });
}

void Coordinator::apply_pins_event(const std::string& origin, const net::guild_api::EventFrame& frame)
{
    if (!frame.channel_id || !frame.resource_id || !is_uuid(*frame.resource_id)) {
        return;
    }

    if (frame.type == "message.unpinned") {
        show_pinned(origin, *frame.channel_id, *frame.resource_id, false);
    }

    PinsChanged changed { .origin = origin, .channel_id = *frame.channel_id, .message_id = *frame.resource_id, .pin = std::nullopt, .edited = std::nullopt };

    if (frame.type == "message.pinned") {
        auto data = net::parse_json<net::guild_api::PinData>(frame.data.str);

        // Null data: unpinned since; a later event says so.
        if (!data) {
            return;
        }

        auto pin = to_pin(std::move(*data));

        if (!pin) {
            return;
        }

        show_pinned(origin, *frame.channel_id, *frame.resource_id, true);
        changed.pin = std::move(*pin);
    } else if (frame.type == "message.updated") {
        changed.edited = parse_message(frame.data.str);

        if (!changed.edited || changed.edited->deleted || is_system(*changed.edited)) {
            return;
        }
    }

    outbox_->push(std::move(changed));
}

void Coordinator::show_pinned(const std::string& origin, const std::string& channel_id, const std::string& message_id, bool pinned)
{
    std::optional<Message> saved;

    for (auto& [key, window] : channel_windows(origin, channel_id)) {
        auto shown = find_shown(window.data.messages, message_id);
        auto held = std::ranges::find(window.later, message_id, &Message::id);
        bool visible = shown != window.data.messages.end();
        const Message* current = visible ? shown->get() : held != window.later.end() ? &*held : nullptr;

        if (current == nullptr || current->pinned == pinned) {
            continue;
        }

        Message updated = *current;
        updated.pinned = pinned;
        saved = updated;

        if (visible) {
            *shown = std::make_shared<const Message>(std::move(updated));
            publish_window(key);
        } else {
            *held = std::move(updated);
        }
    }

    if (saved) {
        save(storage::CacheMessages { origin, { std::move(*saved) } });
    }
}

} // namespace binguschat::core::detail
