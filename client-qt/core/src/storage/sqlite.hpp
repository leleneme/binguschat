// Copyright (c) 2026 leleneme
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

struct sqlite3;
struct sqlite3_stmt;

// A thin RAII layer over the SQLite C API. Every connection belongs to one thread.
namespace binguschat::core::storage {

struct DbError {
    int code = 0;
    std::string message;
};

template <typename T>
using DbResult = std::expected<T, DbError>;

class Statement {
public:
    Statement() = default;
    explicit Statement(sqlite3_stmt* handle) noexcept;

    // Parameters are 1-based, like SQLite's.
    DbResult<void> bind(int index, std::string_view value);

    // Without this, a string literal would convert to bool rather than to std::string_view.
    DbResult<void> bind(int index, const char* value)
    {
        return bind(index, std::string_view { value });
    }

    DbResult<void> bind(int index, std::int64_t value);
    DbResult<void> bind(int index, double value);
    DbResult<void> bind(int index, bool value);
    DbResult<void> bind(int index, std::nullptr_t);

    // NULL when empty.
    template <typename T>
    DbResult<void> bind(int index, const std::optional<T>& value)
    {
        return value ? bind(index, *value) : bind(index, nullptr);
    }

    // True when a row is available, false when the statement is done.
    DbResult<bool> step();

    // Makes the statement ready to run again, with every parameter unbound.
    void reset() noexcept;

    [[nodiscard]] std::int64_t column_int(int index) const;
    [[nodiscard]] double column_double(int index) const;
    [[nodiscard]] std::string column_text(int index) const;
    [[nodiscard]] bool column_bool(int index) const;
    [[nodiscard]] bool column_is_null(int index) const;

private:
    struct Finalizer {
        void operator()(sqlite3_stmt* handle) const noexcept;
    };

    std::unique_ptr<sqlite3_stmt, Finalizer> handle_;
};

class Database {
public:
    // Opens or creates a database file, creating its directory as needed. On POSIX systems the
    // directory is made owner-only (0700) and the file owner-only (0600): it holds session secrets.
    static DbResult<Database> open(const std::filesystem::path& path);

    // A private database that disappears when closed. For tests and as a fallback.
    static DbResult<Database> open_in_memory();

    // Runs one or more statements that return no rows.
    DbResult<void> execute(std::string_view sql);

    DbResult<Statement> prepare(std::string_view sql);

    // Binds the arguments in order and runs a statement that returns no rows. Statements are kept
    // for the next call with the same text.
    template <typename... Args>
    DbResult<void> run(std::string_view sql, const Args&... args)
    {
        auto statement = cached(sql);

        if (!statement) {
            return std::unexpected { std::move(statement.error()) };
        }

        [[maybe_unused]] int index = 0;
        DbResult<void> bound { };

        static_cast<void>(((bound = statement->get().bind(++index, args), bound.has_value()) && ...));

        if (bound) {
            if (auto stepped = statement->get().step(); !stepped) {
                bound = std::unexpected { std::move(stepped.error()) };
            }
        }

        statement->get().reset();
        return bound;
    }

private:
    struct Closer {
        void operator()(sqlite3* handle) const noexcept;
    };

    static DbResult<Database> open_file(const std::string& name, int flags);

    DbResult<std::reference_wrapper<Statement>> cached(std::string_view sql);

    std::unique_ptr<sqlite3, Closer> handle_;

    // After the handle: statements are finalized before the connection closes.
    std::map<std::string, Statement, std::less<>> statements_;
};

// BEGIN IMMEDIATE on creation; rolls back on destruction unless committed.
class Transaction {
public:
    static DbResult<Transaction> begin(Database& database);

    Transaction(Transaction&& other) noexcept;
    Transaction& operator=(Transaction&&) = delete;
    Transaction(const Transaction&) = delete;
    Transaction& operator=(const Transaction&) = delete;
    ~Transaction();

    DbResult<void> commit();

private:
    explicit Transaction(Database& database) noexcept;

    Database* database_ = nullptr;
};

} // namespace binguschat::core::storage
