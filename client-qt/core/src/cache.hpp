// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include <filesystem>
#include <string>

namespace binguschat::core::detail {

// One folder per guild, named after its origin with anything unusual replaced.
[[nodiscard]] std::filesystem::path attachment_folder(const std::filesystem::path& cache_directory, const std::string& origin);

[[nodiscard]] std::filesystem::path attachment_path(const std::filesystem::path& cache_directory, const std::string& origin, const std::string& attachment_id);

} // namespace binguschat::core::detail
