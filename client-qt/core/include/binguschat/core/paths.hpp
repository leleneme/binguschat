// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include <expected>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace binguschat::core {

// Per-user directories for the app, already including the app's own folder. Nothing is created.
struct UserDirectories {
    // Configuration. Linux: $XDG_CONFIG_HOME/binguschat. Windows: %APPDATA%\Binguschat (roams with
    // the user's profile). macOS: ~/Library/Application Support/Binguschat.
    std::filesystem::path config;

    // State the app owns, including the database with this device's sessions. Linux:
    // $XDG_DATA_HOME/binguschat. Windows: %LOCALAPPDATA%\Binguschat (device sessions must not roam
    // to other machines). macOS: ~/Library/Application Support/Binguschat.
    std::filesystem::path data;

    // Disposable files. Linux: $XDG_CACHE_HOME/binguschat. Windows: %LOCALAPPDATA%\Binguschat\Cache.
    // macOS: ~/Library/Caches/Binguschat.
    std::filesystem::path cache;
};

// Reads an environment variable; nullopt when unset.
using EnvironmentLookup = std::function<std::optional<std::string>(std::string_view name)>;

// The XDG Base Directory rules, given an environment: each $XDG_*_HOME is used when set to an
// absolute path, and otherwise its default under $HOME (relative values are ignored, as the
// specification requires). Usable on any platform, which keeps the rules testable.
[[nodiscard]] std::expected<UserDirectories, std::string> xdg_user_directories(const EnvironmentLookup& environment);

// The directories for the running platform: XDG on Linux and other Unix systems, the known
// folders on Windows, the Library folders on macOS.
[[nodiscard]] std::expected<UserDirectories, std::string> user_directories();

// Every directory inside one folder, for running a separate profile (`--data-dir`): data in the
// folder itself, configuration and cache in subfolders. A relative folder is taken from the
// working directory. Nothing is created.
[[nodiscard]] UserDirectories directories_in(const std::filesystem::path& root);

// Where the client's database lives within the data directory.
[[nodiscard]] std::filesystem::path database_path(const UserDirectories& directories);

} // namespace binguschat::core
