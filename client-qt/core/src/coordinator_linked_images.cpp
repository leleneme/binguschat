// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "coordinator.hpp"

#include "cache.hpp"

#include <format>
#include <utility>

namespace binguschat::core::detail {

namespace {

    using namespace std::chrono_literals;

    constexpr std::chrono::milliseconds TIMEOUT = 60s;

} // namespace

void Coordinator::handle_fetch_linked_image(FetchLinkedImage&& command)
{
    if (!cache_directory_) {
        outbox_->push(LinkedImageFailed { command.request, "downloading images needs a cache directory" });
        return;
    }

    std::filesystem::path path = linked_image_folder(*cache_directory_) / std::format("{}", command.request.value);

    net::HttpRequest request;
    request.url = std::move(command.url);
    request.headers.push_back({ "Accept", "image/*" });
    request.response_file = path;
    request.timeout = TIMEOUT;
    request.max_response_bytes = MAX_LINKED_IMAGE_BYTES;
    request.public_only = !policy_.allow_loopback_http;

    flows_[command.request.value] = LinkedImageFlow { std::move(path) };
    send(command.request, std::move(request));
}

void Coordinator::advance(RequestId request, LinkedImageFlow& flow, net::HttpResult&& result)
{
    std::filesystem::path path = std::move(flow.path);
    flows_.erase(request.value);

    if (!result) {
        outbox_->push(LinkedImageFailed { request, std::format("{}: {}", net::to_string(result.error().kind), result.error().detail) });
    } else if (result->status < 200 || result->status >= 300) {
        outbox_->push(LinkedImageFailed { request, std::format("HTTP {}", result->status) });
    } else {
        outbox_->push(LinkedImageReady { request, std::move(path) });
    }
}

} // namespace binguschat::core::detail
