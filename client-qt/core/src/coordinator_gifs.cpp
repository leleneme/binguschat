// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "coordinator.hpp"

#include "net/klipy.hpp"

#include <utility>

namespace binguschat::core::detail {

namespace {

    constexpr std::size_t MAX_TEXT_BYTES = 400;

} // namespace

void Coordinator::handle_search_gifs(SearchGifs&& command)
{
    if (klipy_.key.empty()) {
        outbox_->push(GifSearchFailed { command.request, { GifProblem::INVALID_KEY, "this build has no Klipy API key" } });
        return;
    }

    if (command.page < 1 || command.text.empty() || command.text.size() > MAX_TEXT_BYTES) {
        outbox_->push(GifSearchFailed { command.request, { GifProblem::FAILED, "not a valid search" } });
        return;
    }

    flows_[command.request.value] = GifSearchFlow { };
    send(command.request, net::klipy::search(klipy_.origin, klipy_.key, command.text, command.page));
}

void Coordinator::advance(RequestId request, GifSearchFlow&, net::HttpResult&& result)
{
    flows_.erase(request.value);
    auto page = net::klipy::read_search(result);

    if (!page) {
        outbox_->push(GifSearchFailed { request, std::move(page.error()) });
        return;
    }

    outbox_->push(GifsFound { request, std::move(page->gifs), page->more });
}

void Coordinator::handle_fetch_gif(FetchGif&& command)
{
    if (!net::klipy::is_media(command.url)) {
        outbox_->push(GifFetchFailed { command.request, std::move(command.url), { GifProblem::FAILED, "not a Klipy GIF" } });
        return;
    }

    flows_[command.request.value] = GifFetchFlow { command.url };
    send(command.request, net::klipy::media(command.url));
}

void Coordinator::advance(RequestId request, GifFetchFlow& flow, net::HttpResult&& result)
{
    std::string url = std::move(flow.url);
    flows_.erase(request.value);

    auto image = net::klipy::read_media(std::move(result));

    if (!image) {
        outbox_->push(GifFetchFailed { request, std::move(url), std::move(image.error()) });
        return;
    }

    outbox_->push(GifReady { request, std::move(url), std::move(*image) });
}

} // namespace binguschat::core::detail
