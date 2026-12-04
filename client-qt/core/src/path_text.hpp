// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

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
