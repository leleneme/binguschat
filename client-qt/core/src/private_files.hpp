// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include <cstdio>
#include <filesystem>
#include <memory>

namespace binguschat::core {

// Owner-only means mode 0600 or 0700 on POSIX, and an access list with only the current user on
// Windows.

struct FileCloser {
    void operator()(std::FILE* file) const noexcept
    {
        std::fclose(file);
    }
};

using File = std::unique_ptr<std::FILE, FileCloser>;

// Makes the missing folders up to and including `folder`, each owner-only. Folders that already
// exist are left as they are. False if `folder` does not exist afterwards.
[[nodiscard]] bool create_private_directories(const std::filesystem::path& folder);

// Opens the file for writing, creating it if missing; `truncate` empties an existing one. The file
// is made owner-only even if it existed. Null on failure.
[[nodiscard]] File open_private_file(const std::filesystem::path& path, bool truncate);

} // namespace binguschat::core
