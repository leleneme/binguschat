// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "private_files.hpp"

#include <ranges>
#include <system_error>
#include <vector>

#if defined(_WIN32)
    #include <windows.h>

    #include <aclapi.h>
    #include <fcntl.h>
    #include <io.h>
    #include <sddl.h>

    #include <cstddef>
    #include <cstdint>
    #include <format>
    #include <string>
#else
    #include <cerrno>
    #include <fcntl.h>
    #include <sys/stat.h>
    #include <unistd.h>
#endif

namespace binguschat::core {

namespace {

    namespace fs = std::filesystem;

#if defined(_WIN32)
    struct LocalFreer {
        void operator()(void* memory) const noexcept
        {
            LocalFree(memory);
        }
    };

    using Descriptor = std::unique_ptr<void, LocalFreer>;

    // Full access for the current user alone, with nothing inherited from the parent folder. What
    // is made in a folder inherits its entry, so SQLite's -wal and -shm files are owner-only too.
    Descriptor owner_only(bool folder)
    {
        HANDLE token = nullptr;

        if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
            return nullptr;
        }

        DWORD size = 0;
        GetTokenInformation(token, TokenUser, nullptr, 0, &size);

        std::vector<std::byte> buffer(size);
        bool read = size > 0 && GetTokenInformation(token, TokenUser, buffer.data(), size, &size);
        CloseHandle(token);

        if (!read) {
            return nullptr;
        }

        LPWSTR user = nullptr;

        if (!ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(buffer.data())->User.Sid, &user)) {
            return nullptr;
        }

        std::wstring text = std::format(L"D:P(A;{};FA;;;{})", folder ? L"OICI" : L"", user);
        LocalFree(user);

        PSECURITY_DESCRIPTOR descriptor = nullptr;

        if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(text.c_str(), SDDL_REVISION_1, &descriptor, nullptr)) {
            return nullptr;
        }

        return Descriptor { descriptor };
    }
#endif

    bool create_private_directory(const fs::path& folder)
    {
#if defined(_WIN32)
        Descriptor descriptor = owner_only(true);

        if (!descriptor) {
            return false;
        }

        SECURITY_ATTRIBUTES attributes {
            .nLength = sizeof(SECURITY_ATTRIBUTES),
            .lpSecurityDescriptor = descriptor.get(),
            .bInheritHandle = FALSE,
        };

        return CreateDirectoryW(folder.c_str(), &attributes) || GetLastError() == ERROR_ALREADY_EXISTS;
#else
        return ::mkdir(folder.c_str(), 0700) == 0 || errno == EEXIST;
#endif
    }

} // namespace

bool create_private_directories(const fs::path& folder)
{
    std::error_code error;
    std::vector<fs::path> missing;

    for (fs::path current = folder; !current.empty() && !fs::exists(current, error); current = current.parent_path()) {
        missing.push_back(current);

        if (current == current.parent_path()) {
            break;
        }
    }

    for (const auto& current : missing | std::views::reverse) {
        if (!create_private_directory(current)) {
            return false;
        }
    }

    return fs::is_directory(folder, error);
}

File open_private_file(const fs::path& path, bool truncate)
{
#if defined(_WIN32)
    Descriptor descriptor = owner_only(false);

    if (!descriptor) {
        return nullptr;
    }

    SECURITY_ATTRIBUTES attributes {
        .nLength = sizeof(SECURITY_ATTRIBUTES),
        .lpSecurityDescriptor = descriptor.get(),
        .bInheritHandle = FALSE,
    };

    HANDLE handle = CreateFileW(path.c_str(), GENERIC_WRITE | WRITE_DAC, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        &attributes, truncate ? CREATE_ALWAYS : OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);

    if (handle == INVALID_HANDLE_VALUE) {
        return nullptr;
    }

    // The attributes above apply only to a file that did not exist.
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        BOOL present = FALSE;
        BOOL defaulted = FALSE;
        PACL list = nullptr;

        if (GetSecurityDescriptorDacl(descriptor.get(), &present, &list, &defaulted) && present) {
            SetSecurityInfo(handle, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION, nullptr,
                nullptr, list, nullptr);
        }
    }

    int number = _open_osfhandle(reinterpret_cast<std::intptr_t>(handle), _O_WRONLY | _O_BINARY);

    if (number < 0) {
        CloseHandle(handle);
        return nullptr;
    }

    File file { _fdopen(number, "wb") };

    if (!file) {
        _close(number);
    }

    return file;
#else
    int descriptor = ::open(path.c_str(), O_CREAT | O_WRONLY | O_CLOEXEC | (truncate ? O_TRUNC : 0), 0600);

    if (descriptor < 0) {
        return nullptr;
    }

    // A file that already existed may have looser permissions.
    ::fchmod(descriptor, S_IRUSR | S_IWUSR);

    File file { ::fdopen(descriptor, "wb") };

    if (!file) {
        ::close(descriptor);
    }

    return file;
#endif
}

} // namespace binguschat::core
