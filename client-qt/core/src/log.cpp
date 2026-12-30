// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#include "binguschat/core/log.hpp"

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <format>
#include <fstream>
#include <mutex>
#include <string>
#include <system_error>

namespace binguschat::core {

namespace {

    constexpr std::uintmax_t MAX_FILE_BYTES = 5 * 1024 * 1024;

    struct Log {
        std::mutex mutex;
        std::ofstream file;
    };

    // Never destroyed: other threads and static destructors may still log at exit.
    Log& shared_log()
    {
        static Log& log = *new Log;

        return log;
    }

    void write(std::string_view level, std::string_view message)
    {
        while (message.ends_with('\n') || message.ends_with('\r')) {
            message.remove_suffix(1);
        }

        auto now = std::chrono::floor<std::chrono::milliseconds>(std::chrono::system_clock::now());
        std::string line = std::format("{:%F %T}Z {:<7} {}\n", now, level, message);

        Log& log = shared_log();
        std::lock_guard lock { log.mutex };

        std::fwrite(line.data(), 1, line.size(), stdout);
        std::fflush(stdout);

        if (log.file.is_open()) {
            log.file << line << std::flush;
        }
    }

} // namespace

void log_info(std::string_view message)
{
    write("info", message);
}

void log_warning(std::string_view message)
{
    write("warning", message);
}

void log_error(std::string_view message)
{
    write("error", message);
}

bool open_log_file(const std::filesystem::path& path)
{
    std::error_code error;
    auto size = std::filesystem::file_size(path, error);
    bool start_over = !error && size > MAX_FILE_BYTES;

    Log& log = shared_log();
    std::lock_guard lock { log.mutex };

    log.file.close();
    log.file.clear();
    log.file.open(path, std::ios::binary | (start_over ? std::ios::trunc : std::ios::app));

    return log.file.is_open();
}

} // namespace binguschat::core
