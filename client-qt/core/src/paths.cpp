// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "binguschat/core/paths.hpp"

#include <cstdlib>
#include <system_error>
#include <utility>

#if defined(_WIN32)
    #include <shlobj.h>
    #include <windows.h>
#elif defined(__APPLE__)
    #include <mach-o/dyld.h>

    #include <cstdint>
#else
    #include <pwd.h>
    #include <unistd.h>

    #include <vector>
#endif

namespace binguschat::core {

namespace {

    namespace fs = std::filesystem;

    // Lowercase on XDG systems, where directory names conventionally are.
    constexpr std::string_view XDG_APP_FOLDER = "binguschat";

#if !defined(_WIN32)
    std::optional<std::string> read_environment(std::string_view name)
    {
        std::string key { name };

        // getenv is only unsafe alongside setenv on other threads, which the client never calls.
        const char* value = std::getenv(key.c_str()); // NOLINT(concurrency-mt-unsafe)

        if (value == nullptr) {
            return std::nullopt;
        }

        return std::string { value };
    }
#endif

    // An absolute path from the variable, or nullopt if it is unset, empty or relative.
    std::optional<fs::path> absolute_from(const EnvironmentLookup& environment, std::string_view name)
    {
        auto value = environment(name);

        if (!value || value->empty()) {
            return std::nullopt;
        }

        fs::path path { *value };
        return path.is_absolute() ? std::optional { path } : std::nullopt;
    }

#if defined(_WIN32)
    std::expected<fs::path, std::string> known_folder(const KNOWNFOLDERID& id)
    {
        PWSTR raw = nullptr;
        HRESULT result = SHGetKnownFolderPath(id, KF_FLAG_DEFAULT, nullptr, &raw);

        if (FAILED(result) || raw == nullptr) {
            CoTaskMemFree(raw);
            return std::unexpected { std::string { "cannot locate the user's application data folder" } };
        }

        fs::path path { raw };
        CoTaskMemFree(raw);
        return path;
    }
#elif !defined(__APPLE__)
    // Used only when $HOME is unset: the account's home directory from the password database.
    std::optional<std::string> home_from_passwd()
    {
        passwd entry { };
        passwd* found = nullptr;
        long suggested = sysconf(_SC_GETPW_R_SIZE_MAX);
        std::vector<char> buffer(suggested > 0 ? static_cast<std::size_t>(suggested) : 16384);

        if (getpwuid_r(getuid(), &entry, buffer.data(), buffer.size(), &found) != 0 || found == nullptr || found->pw_dir == nullptr) {
            return std::nullopt;
        }

        return std::string { found->pw_dir };
    }
#endif

} // namespace

std::expected<UserDirectories, std::string> xdg_user_directories(const EnvironmentLookup& environment)
{
    auto home = absolute_from(environment, "HOME");

    auto pick = [&](std::string_view variable, std::string_view fallback) -> std::optional<fs::path> {
        if (auto value = absolute_from(environment, variable)) {
            return *value / XDG_APP_FOLDER;
        }

        if (home) {
            return *home / fallback / XDG_APP_FOLDER;
        }

        return std::nullopt;
    };

    auto config = pick("XDG_CONFIG_HOME", ".config");
    auto data = pick("XDG_DATA_HOME", ".local/share");
    auto cache = pick("XDG_CACHE_HOME", ".cache");

    if (!config || !data || !cache) {
        return std::unexpected { std::string { "cannot locate the home directory: HOME is unset or not absolute" } };
    }

    return UserDirectories { .config = std::move(*config), .data = std::move(*data), .cache = std::move(*cache) };
}

std::expected<UserDirectories, std::string> user_directories()
{
#if defined(_WIN32)
    auto roaming = known_folder(FOLDERID_RoamingAppData);
    auto local = known_folder(FOLDERID_LocalAppData);

    if (!roaming) {
        return std::unexpected { roaming.error() };
    }

    if (!local) {
        return std::unexpected { local.error() };
    }

    return UserDirectories {
        .config = *roaming / "Binguschat",
        .data = *local / "Binguschat",
        .cache = *local / "Binguschat" / "Cache",
    };
#elif defined(__APPLE__)
    auto home = read_environment("HOME");

    if (!home || home->empty()) {
        return std::unexpected { std::string { "cannot locate the home directory: HOME is unset" } };
    }

    fs::path library = fs::path { *home } / "Library";

    return UserDirectories {
        .config = library / "Application Support" / "Binguschat",
        .data = library / "Application Support" / "Binguschat",
        .cache = library / "Caches" / "Binguschat",
    };
#else
    return xdg_user_directories([](std::string_view name) -> std::optional<std::string> {
        auto value = read_environment(name);

        if (name == "HOME" && (!value || value->empty())) {
            return home_from_passwd();
        }

        return value;
    });
#endif
}

UserDirectories directories_in(const std::filesystem::path& root)
{
    std::error_code error;
    std::filesystem::path absolute = std::filesystem::absolute(root, error);

    if (error) {
        absolute = root;
    }

    absolute = absolute.lexically_normal();

    return UserDirectories {
        .config = absolute / "config",
        .data = absolute,
        .cache = absolute / "cache",
    };
}

std::filesystem::path database_path(const UserDirectories& directories)
{
    return directories.data / "binguschat.sqlite3";
}

fs::path executable_directory()
{
#if defined(_WIN32)
    std::wstring buffer(32768, L'\0');
    DWORD length = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
    buffer.resize(length < buffer.size() ? length : 0);

    return fs::path { buffer }.parent_path();
#elif defined(__APPLE__)
    std::uint32_t size = 0;
    _NSGetExecutablePath(nullptr, &size);
    std::string buffer(size, '\0');

    return _NSGetExecutablePath(buffer.data(), &size) == 0 ? fs::path { buffer.c_str() }.parent_path() : fs::path { };
#else
    std::error_code error;

    return fs::read_symlink("/proc/self/exe", error).parent_path();
#endif
}

} // namespace binguschat::core
