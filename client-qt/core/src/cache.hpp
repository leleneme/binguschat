// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>

namespace binguschat::core::detail {

// Downloaded attachments and avatars stay while they are used. A file counts as used when it was
// served or written; its modification time says when.
inline constexpr std::uintmax_t CACHE_LIMIT_BYTES = std::uintmax_t { 150 } * 1024 * 1024;
inline constexpr std::chrono::days CACHE_MAX_AGE { 30 };
inline constexpr std::chrono::hours CACHE_SWEEP_INTERVAL { 6 };

// Pictures pasted from the clipboard are attached once; the copy goes after this.
inline constexpr std::chrono::days PASTED_MAX_AGE { 7 };

// A download untouched for this long is a leftover of a crash.
inline constexpr std::chrono::hours PART_MAX_AGE { 1 };

// A sweep over the limit stops once the cache is this fraction of it.
inline constexpr std::uintmax_t CACHE_SWEEP_TARGET_BYTES = CACHE_LIMIT_BYTES / 10 * 8;

// One folder per guild, named after its origin with anything unusual replaced.
[[nodiscard]] std::filesystem::path attachment_folder(const std::filesystem::path& cache_directory, const std::string& origin);

[[nodiscard]] std::filesystem::path attachment_path(const std::filesystem::path& cache_directory, const std::string& origin, const std::string& attachment_id);

// A video attachment's thumbnail, next to the attachment.
[[nodiscard]] std::filesystem::path thumbnail_path(const std::filesystem::path& cache_directory, const std::string& origin, const std::string& attachment_id);

// A guild's picture, named by its hash. Unset when `hash` is not a SHA-256 in lowercase hex, so it
// cannot leave the folder.
[[nodiscard]] std::optional<std::filesystem::path> guild_icon_path(const std::filesystem::path& cache_directory, const std::string& origin, const std::string& hash);

// A custom emoji's image, named by its hash; unset like guild_icon_path.
[[nodiscard]] std::optional<std::filesystem::path> guild_emoji_path(const std::filesystem::path& cache_directory, const std::string& origin, const std::string& hash);

void touch_cached_file(const std::filesystem::path& file);

struct SweepResult {
    std::size_t files = 0;
    std::uintmax_t bytes = 0;
};

// Removes files of attachments/ and avatars/ not used for CACHE_MAX_AGE, then the least recently
// used until at most CACHE_SWEEP_TARGET_BYTES remain if they exceed CACHE_LIMIT_BYTES. Files still
// downloading (.part) and `keep` stay. Failures are ignored: it is a cache.
SweepResult sweep_cache(const std::filesystem::path& cache_directory, const std::optional<std::filesystem::path>& keep,
    std::filesystem::file_time_type now);

// Removes downloads that never finished (.part) under attachments/ and avatars/, and pasted
// pictures older than PASTED_MAX_AGE.
SweepResult clean_cache_leftovers(const std::filesystem::path& cache_directory, std::filesystem::file_time_type now);

} // namespace binguschat::core::detail
