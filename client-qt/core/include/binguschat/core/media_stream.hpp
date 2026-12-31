// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>

namespace binguschat::core {

// A video file on a server, downloaded in parts as it is read. Thread-safe.
class MediaStream {
public:
    virtual ~MediaStream() = default;

    // Reads up to `into.size()` bytes at `offset`, waiting for the network. 0 at the end; nothing when
    // it failed or was closed. Not for the UI thread.
    [[nodiscard]] virtual std::optional<std::size_t> read(std::int64_t offset, std::span<char> into) = 0;

    // In bytes, waiting for the first answer. Not for the UI thread.
    [[nodiscard]] virtual std::optional<std::int64_t> size() = 0;

    // Stops downloading; reads that wait return at once.
    virtual void close() = 0;

    // Why it failed; empty while it has not.
    [[nodiscard]] virtual std::string failure() const = 0;

protected:
    MediaStream() = default;
    MediaStream(const MediaStream&) = delete;
    MediaStream& operator=(const MediaStream&) = delete;
    MediaStream(MediaStream&&) = delete;
    MediaStream& operator=(MediaStream&&) = delete;
};

} // namespace binguschat::core
