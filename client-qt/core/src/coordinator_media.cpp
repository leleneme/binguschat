// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "coordinator.hpp"

#include "net/api.hpp"
#include "validation.hpp"

#include <algorithm>
#include <utility>

namespace binguschat::core::detail {

void Coordinator::handle_open_media(OpenMedia&& open)
{
    std::erase_if(media_streams_, [](const std::weak_ptr<RangeStream>& stream) { return stream.expired(); });

    net::HttpRequest request;

    if (open.origin.empty()) {
        request.url = std::move(open.target);
        request.public_only = !policy_.allow_loopback_http;
    } else {
        auto guild = guilds_.find(open.origin);

        if (guild == guilds_.end() || !is_uuid(open.target)) {
            open.stream->fail("no session with this guild");
            return;
        }

        request = net::guild_api::read_attachment(open.origin, open.target);
        net::authorize(request, guild->second.token);
    }

    media_streams_.push_back(open.stream);
    open.stream->begin(*http_, std::move(request));
}

void Coordinator::close_media()
{
    for (const auto& stream : media_streams_) {
        if (auto open = stream.lock()) {
            open->close();
        }
    }

    media_streams_.clear();
}

} // namespace binguschat::core::detail
