// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include "binguschat/core/media_stream.hpp"
#include "net/http_client.hpp"

#include <condition_variable>
#include <map>
#include <memory>
#include <mutex>

namespace binguschat::core::detail {

// Reads a file with HTTP range requests, a few blocks ahead of the reader, and keeps the blocks used
// last in memory.
class RangeStream final : public MediaStream, public std::enable_shared_from_this<RangeStream> {
public:
    static constexpr std::int64_t BLOCK_BYTES = 512 * 1024;
    static constexpr std::int64_t BLOCKS_AHEAD = 4;
    static constexpr std::size_t MAX_BLOCKS = 48;

    // What each request looks like, without its range. `http` must stay until close().
    void begin(net::HttpClient& http, net::HttpRequest request);
    void fail(std::string reason);

    [[nodiscard]] std::optional<std::size_t> read(std::int64_t offset, std::span<char> into) override;
    [[nodiscard]] std::optional<std::int64_t> size() override;
    void close() override;
    [[nodiscard]] std::string failure() const override;

private:
    struct Block {
        bool ready = false;
        std::string data;
        std::optional<net::HttpRequestId> request;

        // Which request is the block's own: a dropped block's may still answer.
        std::uint64_t serial = 0;
        int attempts = 0;
        std::uint64_t used = 0;
    };

    // All with the mutex held.
    void want(std::int64_t index);
    void want_from(std::int64_t index);
    void request_block(std::int64_t index, Block& block);
    void drop_old_blocks(std::int64_t keep_from);
    void fail_locked(std::string reason);

    void received(std::int64_t index, std::uint64_t serial, net::HttpResult&& result);

    mutable std::mutex mutex_;
    std::condition_variable changed_;
    net::HttpClient* http_ = nullptr;
    net::HttpRequest request_;
    std::map<std::int64_t, Block> blocks_;
    std::optional<std::int64_t> size_;
    std::string failure_;
    std::uint64_t uses_ = 0;
    std::uint64_t serials_ = 0;
    bool closed_ = false;
};

} // namespace binguschat::core::detail
