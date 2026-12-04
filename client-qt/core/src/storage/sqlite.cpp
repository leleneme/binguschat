// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "storage/sqlite.hpp"

#include "path_text.hpp"

#include <sqlite3.h>

#include <format>
#include <limits>
#include <stdexcept>
#include <system_error>
#include <utility>

#if !defined(_WIN32)
    #include <fcntl.h>
    #include <unistd.h>
#endif

namespace binguschat::core::storage {

namespace {

    constexpr int BUSY_TIMEOUT_MS = 5000;
    constexpr std::size_t MAX_CACHED_STATEMENTS = 64;

    DbError error_of(sqlite3* handle, int code)
    {
        const char* message = handle != nullptr ? sqlite3_errmsg(handle) : sqlite3_errstr(code);
        return DbError { code, message != nullptr ? message : "unknown SQLite error" };
    }

    int length_of(std::string_view text)
    {
        // SQLite takes int lengths; nothing we store comes near that.
        return text.size() > static_cast<std::size_t>(std::numeric_limits<int>::max())
            ? -1
            : static_cast<int>(text.size());
    }

    DbResult<void> checked(sqlite3* handle, int code)
    {
        if (code != SQLITE_OK) {
            return std::unexpected { error_of(handle, code) };
        }

        return { };
    }

    // Creates the directory and the file with owner-only permissions before SQLite opens it, so the
    // file is never readable by others. SQLite gives its -wal and -shm files the same permissions as
    // the database.
    DbResult<void> prepare_file(const std::filesystem::path& path)
    {
        namespace fs = std::filesystem;
        std::error_code error;

        if (path.has_parent_path() && !fs::exists(path.parent_path(), error)) {
            fs::create_directories(path.parent_path(), error);

            if (error) {
                return std::unexpected { DbError { SQLITE_CANTOPEN,
                    std::format("cannot create {}: {}", path_text(path.parent_path()), error.message()) } };
            }

#if defined(_WIN32)
            throw std::logic_error { "not implemented on Windows: owner-only database folder" };
#else
            fs::permissions(path.parent_path(), fs::perms::owner_all, fs::perm_options::replace, error);
#endif
        }

#if !defined(_WIN32)
        int descriptor = ::open(path.c_str(), O_CREAT | O_WRONLY | O_CLOEXEC, 0600);

        if (descriptor < 0) {
            return std::unexpected { DbError { SQLITE_CANTOPEN, std::format("cannot create {}", path_text(path)) } };
        }

        ::close(descriptor);

        // An existing file from an older build may have looser permissions.
        fs::permissions(path, fs::perms::owner_read | fs::perms::owner_write, fs::perm_options::replace, error);
#else
        throw std::logic_error { "not implemented on Windows: owner-only database file" };
#endif

        return { };
    }

} // namespace

Statement::Statement(sqlite3_stmt* handle) noexcept
    : handle_ { handle }
{
}

void Statement::Finalizer::operator()(sqlite3_stmt* handle) const noexcept
{
    sqlite3_finalize(handle);
}

DbResult<void> Statement::bind(int index, std::string_view value)
{
    sqlite3_stmt* handle = handle_.get();
    return checked(sqlite3_db_handle(handle), sqlite3_bind_text(handle, index, value.data(), length_of(value), SQLITE_TRANSIENT));
}

DbResult<void> Statement::bind(int index, std::int64_t value)
{
    sqlite3_stmt* handle = handle_.get();
    return checked(sqlite3_db_handle(handle), sqlite3_bind_int64(handle, index, value));
}

DbResult<void> Statement::bind(int index, double value)
{
    sqlite3_stmt* handle = handle_.get();
    return checked(sqlite3_db_handle(handle), sqlite3_bind_double(handle, index, value));
}

DbResult<void> Statement::bind(int index, bool value)
{
    return bind(index, std::int64_t { value ? 1 : 0 });
}

DbResult<void> Statement::bind(int index, std::nullptr_t)
{
    sqlite3_stmt* handle = handle_.get();
    return checked(sqlite3_db_handle(handle), sqlite3_bind_null(handle, index));
}

DbResult<bool> Statement::step()
{
    sqlite3_stmt* handle = handle_.get();
    int code = sqlite3_step(handle);

    if (code == SQLITE_ROW) {
        return true;
    }

    if (code == SQLITE_DONE) {
        return false;
    }

    return std::unexpected { error_of(sqlite3_db_handle(handle), code) };
}

void Statement::reset() noexcept
{
    sqlite3_reset(handle_.get());
    sqlite3_clear_bindings(handle_.get());
}

std::int64_t Statement::column_int(int index) const
{
    return sqlite3_column_int64(handle_.get(), index);
}

double Statement::column_double(int index) const
{
    return sqlite3_column_double(handle_.get(), index);
}

std::string Statement::column_text(int index) const
{
    const unsigned char* text = sqlite3_column_text(handle_.get(), index);
    int bytes = sqlite3_column_bytes(handle_.get(), index);

    if (text == nullptr) {
        return { };
    }

    return std::string { reinterpret_cast<const char*>(text), static_cast<std::size_t>(bytes) };
}

bool Statement::column_bool(int index) const
{
    return column_int(index) != 0;
}

bool Statement::column_is_null(int index) const
{
    return sqlite3_column_type(handle_.get(), index) == SQLITE_NULL;
}

void Database::Closer::operator()(sqlite3* handle) const noexcept
{
    // Statements are always finalized first: they never outlive the code that prepared them.
    sqlite3_close(handle);
}

DbResult<Database> Database::open(const std::filesystem::path& path)
{
    if (auto prepared = prepare_file(path); !prepared) {
        return std::unexpected { std::move(prepared.error()) };
    }

    auto database = open_file(path_text(path), SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE);

    if (!database) {
        return database;
    }

    // WAL lets readers proceed during writes; NORMAL sync is durable across application crashes.
    if (auto configured = database->execute("PRAGMA journal_mode = WAL; PRAGMA synchronous = NORMAL;"); !configured) {
        return std::unexpected { std::move(configured.error()) };
    }

    return database;
}

DbResult<Database> Database::open_in_memory()
{
    return open_file(":memory:", SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_MEMORY);
}

DbResult<Database> Database::open_file(const std::string& name, int flags)
{
    sqlite3* raw = nullptr;
    int code = sqlite3_open_v2(name.c_str(), &raw, flags | SQLITE_OPEN_NOMUTEX | SQLITE_OPEN_EXRESCODE, nullptr);

    Database database;
    database.handle_.reset(raw);

    if (code != SQLITE_OK) {
        return std::unexpected { error_of(raw, code) };
    }

    sqlite3_busy_timeout(raw, BUSY_TIMEOUT_MS);

    if (auto configured = database.execute("PRAGMA foreign_keys = ON; PRAGMA trusted_schema = OFF;"); !configured) {
        return std::unexpected { std::move(configured.error()) };
    }

    return database;
}

DbResult<void> Database::execute(std::string_view sql)
{
    std::string text { sql };
    char* message = nullptr;
    int code = sqlite3_exec(handle_.get(), text.c_str(), nullptr, nullptr, &message);

    if (code != SQLITE_OK) {
        DbError error { code, message != nullptr ? message : sqlite3_errstr(code) };
        sqlite3_free(message);
        return std::unexpected { std::move(error) };
    }

    return { };
}

DbResult<Statement> Database::prepare(std::string_view sql)
{
    sqlite3_stmt* raw = nullptr;
    int code = sqlite3_prepare_v3(handle_.get(), sql.data(), length_of(sql), 0, &raw, nullptr);

    if (code != SQLITE_OK) {
        sqlite3_finalize(raw);
        return std::unexpected { error_of(handle_.get(), code) };
    }

    return Statement { raw };
}

DbResult<std::reference_wrapper<Statement>> Database::cached(std::string_view sql)
{
    if (auto found = statements_.find(sql); found != statements_.end()) {
        return found->second;
    }

    // Statements built from changing text would otherwise pile up.
    if (statements_.size() >= MAX_CACHED_STATEMENTS) {
        statements_.clear();
    }

    sqlite3_stmt* raw = nullptr;
    int code = sqlite3_prepare_v3(handle_.get(), sql.data(), length_of(sql), SQLITE_PREPARE_PERSISTENT, &raw, nullptr);

    if (code != SQLITE_OK) {
        sqlite3_finalize(raw);
        return std::unexpected { error_of(handle_.get(), code) };
    }

    return statements_.emplace(std::string { sql }, Statement { raw }).first->second;
}

DbResult<Transaction> Transaction::begin(Database& database)
{
    if (auto begun = database.execute("BEGIN IMMEDIATE"); !begun) {
        return std::unexpected { std::move(begun.error()) };
    }

    return Transaction { database };
}

Transaction::Transaction(Database& database) noexcept
    : database_ { &database }
{
}

Transaction::Transaction(Transaction&& other) noexcept
    : database_ { std::exchange(other.database_, nullptr) }
{
}

Transaction::~Transaction()
{
    if (database_ != nullptr) {
        static_cast<void>(database_->execute("ROLLBACK"));
    }
}

DbResult<void> Transaction::commit()
{
    auto committed = database_->execute("COMMIT");

    if (committed) {
        database_ = nullptr;
    }

    return committed;
}

} // namespace binguschat::core::storage
