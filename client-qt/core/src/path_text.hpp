// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include <filesystem>
#include <string>

namespace binguschat::core {

// A path as UTF-8 on every platform; path::string() uses the ANSI code page on Windows and can throw.
[[nodiscard]] inline std::string path_text(const std::filesystem::path& path)
{
    std::u8string text = path.u8string();
    return { text.begin(), text.end() };
}

} // namespace binguschat::core
