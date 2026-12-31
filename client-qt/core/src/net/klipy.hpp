// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include "net/http.hpp"

#include "binguschat/core/core.hpp"

#include <expected>
#include <string>
#include <string_view>
#include <vector>

// The GIF service (https://docs.klipy.com). Its key is part of every request's path.
namespace binguschat::core::net::klipy {

struct Page {
    std::vector<Gif> gifs;
    bool more = false;
};

// Pages count from 1. Without text, what is trending.
[[nodiscard]] HttpRequest search(const std::string& origin, const std::string& key, std::string_view text, int page);
[[nodiscard]] std::expected<Page, GifFailure> read_search(const HttpResult& result);

// Whether `url` is a file on Klipy's own servers.
[[nodiscard]] bool is_media(std::string_view url);

[[nodiscard]] HttpRequest media(const std::string& url);
[[nodiscard]] std::expected<std::string, GifFailure> read_media(HttpResult&& result);

} // namespace binguschat::core::net::klipy
