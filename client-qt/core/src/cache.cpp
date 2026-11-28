// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "cache.hpp"

#include <algorithm>

namespace binguschat::core::detail {

std::filesystem::path attachment_folder(const std::filesystem::path& cache_directory, const std::string& origin)
{
    std::string folder = origin;
    std::ranges::replace_if(folder, [](char c) { return !((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '-'); }, '_');

    return cache_directory / "attachments" / folder;
}

std::filesystem::path attachment_path(const std::filesystem::path& cache_directory, const std::string& origin, const std::string& attachment_id)
{
    return attachment_folder(cache_directory, origin) / attachment_id;
}

} // namespace binguschat::core::detail
