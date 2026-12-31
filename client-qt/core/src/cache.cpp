// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "cache.hpp"

#include <algorithm>
#include <vector>

namespace binguschat::core::detail {

namespace {

    bool is_sha256(const std::string& hash)
    {
        return hash.size() == 64 && std::ranges::all_of(hash, [](char c) { return (c >= 'a' && c <= 'f') || (c >= '0' && c <= '9'); });
    }

} // namespace

std::filesystem::path attachment_folder(const std::filesystem::path& cache_directory, const std::string& origin)
{
    std::string folder = origin;
    std::ranges::replace_if(folder, [](char c) { return !((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '-'); }, '_');

    return cache_directory / "attachments" / folder;
}

std::string attachment_name(const std::string& attachment_id, const std::optional<std::string>& hash)
{
    return hash && is_sha256(*hash) ? *hash : attachment_id;
}

std::filesystem::path attachment_path(const std::filesystem::path& cache_directory, const std::string& origin, const std::string& name)
{
    return attachment_folder(cache_directory, origin) / name;
}

std::optional<std::filesystem::path> guild_icon_path(const std::filesystem::path& cache_directory, const std::string& origin, const std::string& hash)
{
    if (!is_sha256(hash)) {
        return std::nullopt;
    }

    return attachment_folder(cache_directory, origin) / ("icon-" + hash + ".webp");
}

std::optional<std::filesystem::path> guild_emoji_path(const std::filesystem::path& cache_directory, const std::string& origin, const std::string& hash)
{
    if (!is_sha256(hash)) {
        return std::nullopt;
    }

    return attachment_folder(cache_directory, origin) / ("emoji-" + hash + ".webp");
}

std::filesystem::path linked_image_folder(const std::filesystem::path& cache_directory)
{
    return cache_directory / "linked";
}

void touch_cached_file(const std::filesystem::path& file)
{
    std::error_code ignored;
    std::filesystem::last_write_time(file, std::filesystem::file_time_type::clock::now(), ignored);
}

SweepResult sweep_cache(const std::filesystem::path& cache_directory, const std::optional<std::filesystem::path>& keep,
    std::filesystem::file_time_type now)
{
    struct Entry {
        std::filesystem::path path;
        std::filesystem::file_time_type used;
        std::uintmax_t size;
    };

    std::vector<Entry> entries;
    std::uintmax_t total = 0;

    for (const char* folder : { "attachments", "avatars", "linked" }) {
        std::error_code error;
        std::filesystem::recursive_directory_iterator walk { cache_directory / folder, std::filesystem::directory_options::skip_permission_denied, error };

        for (; !error && walk != std::filesystem::recursive_directory_iterator { }; walk.increment(error)) {
            std::error_code entry_error;

            if (!walk->is_regular_file(entry_error) || walk->path().extension() == ".part") {
                continue;
            }

            auto used = walk->last_write_time(entry_error);
            auto size = walk->file_size(entry_error);

            if (entry_error) {
                continue;
            }

            total += size;
            entries.push_back({ walk->path(), used, size });
        }
    }

    SweepResult result;

    auto remove = [&](const Entry& entry) {
        std::error_code ignored;

        if (std::filesystem::remove(entry.path, ignored)) {
            ++result.files;
            result.bytes += entry.size;
            total -= entry.size;
        }
    };

    auto kept = [&](const Entry& entry) { return keep && entry.path == *keep; };

    std::vector<Entry> remaining;

    for (auto& entry : entries) {
        if (!kept(entry) && now - entry.used > CACHE_MAX_AGE) {
            remove(entry);
        } else {
            remaining.push_back(std::move(entry));
        }
    }

    if (total <= CACHE_LIMIT_BYTES) {
        return result;
    }

    std::ranges::sort(remaining, {}, &Entry::used);

    for (const auto& entry : remaining) {
        if (total <= CACHE_SWEEP_TARGET_BYTES) {
            break;
        }

        if (!kept(entry)) {
            remove(entry);
        }
    }

    return result;
}

SweepResult clean_cache_leftovers(const std::filesystem::path& cache_directory, std::filesystem::file_time_type now)
{
    SweepResult result;

    auto remove_older_than = [&](const std::filesystem::path& folder, auto age, bool only_parts) {
        std::error_code error;
        std::filesystem::recursive_directory_iterator walk { folder, std::filesystem::directory_options::skip_permission_denied, error };

        for (; !error && walk != std::filesystem::recursive_directory_iterator { }; walk.increment(error)) {
            std::error_code entry_error;

            if (!walk->is_regular_file(entry_error) || (only_parts && walk->path().extension() != ".part")) {
                continue;
            }

            auto used = walk->last_write_time(entry_error);
            auto size = walk->file_size(entry_error);

            if (!entry_error && now - used > age && std::filesystem::remove(walk->path(), entry_error)) {
                ++result.files;
                result.bytes += size;
            }
        }
    };

    remove_older_than(cache_directory / "attachments", PART_MAX_AGE, true);
    remove_older_than(cache_directory / "avatars", PART_MAX_AGE, true);
    remove_older_than(cache_directory / "pasted", PASTED_MAX_AGE, false);
    remove_older_than(cache_directory / "thumbnails", PASTED_MAX_AGE, false);
    remove_older_than(linked_image_folder(cache_directory), std::chrono::seconds { 0 }, false);

    return result;
}

} // namespace binguschat::core::detail
