// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "net/klipy.hpp"

#include "net/api.hpp"
#include "net/json.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <format>
#include <optional>
#include <utility>

namespace binguschat::core::net::klipy {

namespace detail {

    // Named namespace, not anonymous: see the note in json.hpp.
    struct Media {
        std::string url;
        std::uint32_t width = 0;
        std::uint32_t height = 0;
    };

    struct Formats {
        std::optional<Media> webp;
    };

    struct Sizes {
        std::optional<Formats> hd;
        std::optional<Formats> sm;
    };

    struct Item {
        std::optional<std::string> title;

        // Other things than GIFs, such as ads, have none.
        std::optional<Sizes> file;
    };

    struct Items {
        std::vector<Item> data;
        bool has_next = false;
    };

    struct SearchResponse {
        Items data;
    };

} // namespace detail

namespace {

    using namespace std::chrono_literals;

    constexpr int PAGE_SIZE = 24;
    constexpr std::chrono::milliseconds TIMEOUT = 15s;

    std::expected<void, GifFailure> check(const HttpResult& result)
    {
        auto problem = [](GifProblem kind, std::string message) { return std::unexpected { GifFailure { kind, std::move(message) } }; };

        if (!result) {
            const HttpError& error = result.error();
            std::string message = std::format("{}: {}", to_string(error.kind), error.detail);

            switch (error.kind) {
            case HttpErrorKind::INVALID_REQUEST:
            case HttpErrorKind::INSECURE_URL:
            case HttpErrorKind::TOO_LARGE:
                return problem(GifProblem::FAILED, std::move(message));
            default:
                return problem(GifProblem::UNREACHABLE, std::move(message));
            }
        }

        int status = result->status;
        std::string message = std::format("HTTP {}", status);

        if (status >= 200 && status < 300) {
            return { };
        }

        if (status == 429) {
            return problem(GifProblem::RATE_LIMITED, std::move(message));
        }

        if (status >= 500) {
            return problem(GifProblem::UNREACHABLE, std::move(message));
        }

        // An unknown key is a 404 like any other, told apart only by its message.
        if (status == 401 || result->body.contains("API key")) {
            return problem(GifProblem::INVALID_KEY, "Klipy refused the API key");
        }

        return problem(GifProblem::FAILED, std::move(message));
    }

} // namespace

HttpRequest search(const std::string& origin, const std::string& key, std::string_view text, int page)
{
    std::string url = std::format("{}/api/v1/{}/gifs/{}?page={}&per_page={}&format_filter=webp&content_filter=medium", origin, key,
        text.empty() ? "trending" : "search", page, PAGE_SIZE);

    if (!text.empty()) {
        url += std::format("&q={}", query_escape(text));
    }

    HttpRequest request = api_request(HttpMethod::GET, std::move(url));
    request.secret = key;
    request.timeout = TIMEOUT;
    return request;
}

std::expected<Page, GifFailure> read_search(const HttpResult& result)
{
    if (auto checked = check(result); !checked) {
        return std::unexpected { std::move(checked.error()) };
    }

    auto response = parse_json<detail::SearchResponse>(result->body);

    if (!response) {
        return std::unexpected { GifFailure { GifProblem::FAILED, std::move(response.error().message) } };
    }

    Page page { .gifs = { }, .more = response->data.has_next };

    for (auto& item : response->data.data) {
        if (!item.file || !item.file->hd || !item.file->hd->webp || !item.file->sm || !item.file->sm->webp) {
            continue;
        }

        detail::Media& preview = *item.file->sm->webp;

        page.gifs.push_back(Gif {
            .title = std::move(item.title).value_or(""),
            .url = std::move(item.file->hd->webp->url),
            .preview = std::move(preview.url),
            .width = preview.width,
            .height = preview.height,
        });
    }

    return page;
}

bool is_media(std::string_view url)
{
    constexpr std::string_view SCHEME = "https://";

    if (!url.starts_with(SCHEME)) {
        return false;
    }

    url.remove_prefix(SCHEME.size());
    std::string_view host = url.substr(0, url.find_first_of("/?#"));
    bool plain = std::ranges::all_of(host, [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '-'; });

    return plain && (host.ends_with(".klipy.com") || host.ends_with(".klipy.co"));
}

HttpRequest media(const std::string& url)
{
    HttpRequest request;
    request.url = url;
    request.headers.push_back({ "Accept", "image/*" });
    return request;
}

std::expected<std::string, GifFailure> read_media(HttpResult&& result)
{
    if (auto checked = check(result); !checked) {
        return std::unexpected { std::move(checked.error()) };
    }

    return std::move(result->body);
}

} // namespace binguschat::core::net::klipy
