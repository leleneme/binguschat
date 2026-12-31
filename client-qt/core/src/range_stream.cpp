// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "range_stream.hpp"

#include <algorithm>
#include <charconv>
#include <format>
#include <iterator>
#include <utility>

namespace binguschat::core::detail {

namespace {

    using namespace std::chrono_literals;

    constexpr std::chrono::milliseconds BLOCK_TIMEOUT = 60s;
    constexpr int MAX_ATTEMPTS = 3;

    struct Range {
        std::int64_t first = 0;
        std::int64_t total = 0;
    };

    // "bytes 0-99/1234"
    std::optional<Range> parse_range(std::string_view value)
    {
        constexpr std::string_view UNIT = "bytes ";

        if (!value.starts_with(UNIT)) {
            return std::nullopt;
        }

        value.remove_prefix(UNIT.size());
        std::size_t dash = value.find('-');
        std::size_t slash = value.find('/');

        if (dash == std::string_view::npos || slash == std::string_view::npos) {
            return std::nullopt;
        }

        auto number = [](std::string_view text) -> std::optional<std::int64_t> {
            std::int64_t result = 0;
            auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), result);
            return error == std::errc { } && end == text.data() + text.size() && result >= 0 ? std::optional { result } : std::nullopt;
        };

        auto first = number(value.substr(0, dash));
        auto total = number(value.substr(slash + 1));
        return first && total ? std::optional { Range { *first, *total } } : std::nullopt;
    }

} // namespace

void RangeStream::begin(net::HttpClient& http, net::HttpRequest request)
{
    std::scoped_lock lock { mutex_ };

    if (closed_) {
        return;
    }

    http_ = &http;
    request_ = std::move(request);
    request_.timeout = BLOCK_TIMEOUT;
    request_.max_response_bytes = static_cast<std::size_t>(BLOCK_BYTES);

    want(0);
    changed_.notify_all();
}

void RangeStream::fail(std::string reason)
{
    std::scoped_lock lock { mutex_ };
    fail_locked(std::move(reason));
}

void RangeStream::fail_locked(std::string reason)
{
    if (failure_.empty()) {
        failure_ = std::move(reason);
    }

    changed_.notify_all();
}

std::optional<std::size_t> RangeStream::read(std::int64_t offset, std::span<char> into)
{
    if (offset < 0) {
        return std::nullopt;
    }

    std::int64_t index = offset / BLOCK_BYTES;
    std::unique_lock lock { mutex_ };

    changed_.wait(lock, [&] { return closed_ || !failure_.empty() || size_; });

    while (true) {
        if (closed_ || !failure_.empty()) {
            return std::nullopt;
        }

        if (offset >= *size_ || into.empty()) {
            return 0;
        }

        want_from(index);

        if (auto found = blocks_.find(index); found != blocks_.end() && found->second.ready) {
            const std::string& data = found->second.data;
            std::size_t from = static_cast<std::size_t>(offset - index * BLOCK_BYTES);

            if (from >= data.size()) {
                fail_locked("the server sent less than it said");
                return std::nullopt;
            }

            std::size_t count = std::min(into.size(), data.size() - from);
            std::copy_n(data.data() + from, count, into.data());
            return count;
        }

        changed_.wait(lock);
    }
}

std::optional<std::int64_t> RangeStream::size()
{
    std::unique_lock lock { mutex_ };
    changed_.wait(lock, [&] { return closed_ || !failure_.empty() || size_; });
    return size_;
}

void RangeStream::close()
{
    std::scoped_lock lock { mutex_ };

    if (closed_) {
        return;
    }

    closed_ = true;

    for (auto& [index, block] : blocks_) {
        if (block.request && http_ != nullptr) {
            http_->cancel(*block.request);
        }
    }

    http_ = nullptr;
    blocks_.clear();
    changed_.notify_all();
}

std::string RangeStream::failure() const
{
    std::scoped_lock lock { mutex_ };
    return failure_;
}

void RangeStream::want_from(std::int64_t index)
{
    std::int64_t last = (*size_ - 1) / BLOCK_BYTES;

    for (std::int64_t next = index; next <= std::min(last, index + BLOCKS_AHEAD); ++next) {
        want(next);
    }

    drop_old_blocks(index);
}

void RangeStream::want(std::int64_t index)
{
    Block& block = blocks_[index];
    block.used = ++uses_;

    if (!block.ready && !block.request) {
        request_block(index, block);
    }
}

void RangeStream::request_block(std::int64_t index, Block& block)
{
    if (http_ == nullptr || !failure_.empty()) {
        return;
    }

    net::HttpRequest request = request_;
    std::int64_t first = index * BLOCK_BYTES;
    request.headers.push_back({ "Range", std::format("bytes={}-{}", first, first + BLOCK_BYTES - 1) });

    ++block.attempts;
    block.serial = ++serials_;

    auto started = http_->start(std::move(request), [stream = weak_from_this(), index, serial = block.serial](net::HttpResult result) {
        if (auto self = stream.lock()) {
            self->received(index, serial, std::move(result));
        }
    });

    if (started) {
        block.request = *started;
    } else {
        fail_locked("the app is too busy");
    }
}

void RangeStream::drop_old_blocks(std::int64_t keep_from)
{
    while (blocks_.size() > MAX_BLOCKS) {
        auto oldest = blocks_.end();

        for (auto block = blocks_.begin(); block != blocks_.end(); ++block) {
            bool needed = block->first >= keep_from && block->first <= keep_from + BLOCKS_AHEAD;

            if (!needed && (oldest == blocks_.end() || block->second.used < oldest->second.used)) {
                oldest = block;
            }
        }

        if (oldest == blocks_.end()) {
            return;
        }

        if (oldest->second.request) {
            http_->cancel(*oldest->second.request);
        }

        blocks_.erase(oldest);
    }
}

void RangeStream::received(std::int64_t index, std::uint64_t serial, net::HttpResult&& result)
{
    std::scoped_lock lock { mutex_ };
    auto found = blocks_.find(index);

    if (closed_ || found == blocks_.end() || found->second.serial != serial) {
        return;
    }

    Block& block = found->second;
    block.request.reset();

    if (!result) {
        bool again = result.error().kind != net::HttpErrorKind::TOO_LARGE && block.attempts < MAX_ATTEMPTS;

        if (again) {
            request_block(index, block);
        } else if (result.error().kind == net::HttpErrorKind::TOO_LARGE) {
            fail_locked("the server cannot send it in parts");
        } else {
            fail_locked(std::format("{}: {}", net::to_string(result.error().kind), result.error().detail));
        }

        return;
    }

    std::int64_t first = index * BLOCK_BYTES;

    if (result->status == 206) {
        auto range = parse_range(result->header("Content-Range").value_or(""));
        std::int64_t length = static_cast<std::int64_t>(result->body.size());

        if (!range || range->first != first || (size_ && *size_ != range->total) || range->total == 0
            || length != std::min(BLOCK_BYTES, range->total - first)) {
            fail_locked("the server sent another part than asked for");
            return;
        }

        size_ = range->total;
    } else if (result->status == 200 && index == 0 && !result->body.empty()) {
        // The whole file, small enough for one block.
        size_ = static_cast<std::int64_t>(result->body.size());
    } else {
        fail_locked(std::format("HTTP {}", result->status));
        return;
    }

    block.data = std::move(result->body);
    block.ready = true;
    changed_.notify_all();
}

} // namespace binguschat::core::detail
