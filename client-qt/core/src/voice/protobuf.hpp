// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

// The parts of the protobuf wire format that signaling needs.
namespace binguschat::core::detail::protobuf {

enum class WireType {
    VARINT = 0,
    FIXED64 = 1,
    BYTES = 2,
    FIXED32 = 5,
};

struct Field {
    std::uint32_t number = 0;
    WireType type = WireType::VARINT;

    // The value of a number, or the content of a length-delimited field.
    std::uint64_t value = 0;
    std::string_view bytes;
};

class Reader {
public:
    explicit Reader(std::string_view data)
        : data_ { data }
    {
    }

    // Nothing at the end, or once the input turns out to be malformed.
    [[nodiscard]] std::optional<Field> next()
    {
        if (!ok_ || data_.empty()) {
            return std::nullopt;
        }

        std::uint64_t key = 0;

        if (!varint(key) || (key >> 3) == 0 || (key >> 3) > 0x1FFFFFFF) {
            return fail();
        }

        Field field { .number = static_cast<std::uint32_t>(key >> 3), .type = static_cast<WireType>(key & 7), .value = 0, .bytes = { } };

        switch (field.type) {
        case WireType::VARINT:
            return varint(field.value) ? std::optional { field } : fail();
        case WireType::FIXED64:
            return fixed(8, field.value) ? std::optional { field } : fail();
        case WireType::FIXED32:
            return fixed(4, field.value) ? std::optional { field } : fail();
        case WireType::BYTES: {
            std::uint64_t size = 0;

            if (!varint(size) || size > data_.size()) {
                return fail();
            }

            field.bytes = data_.substr(0, static_cast<std::size_t>(size));
            data_.remove_prefix(static_cast<std::size_t>(size));
            return field;
        }
        }

        return fail();
    }

    [[nodiscard]] bool ok() const noexcept
    {
        return ok_;
    }

    // One value of a packed repeated number.
    [[nodiscard]] std::optional<std::uint64_t> packed()
    {
        std::uint64_t value = 0;

        if (data_.empty() || !varint(value)) {
            return std::nullopt;
        }

        return value;
    }

private:
    std::optional<Field> fail()
    {
        ok_ = false;
        return std::nullopt;
    }

    bool varint(std::uint64_t& value)
    {
        value = 0;

        for (unsigned shift = 0; shift < 64 && !data_.empty(); shift += 7) {
            auto byte = static_cast<unsigned char>(data_.front());
            data_.remove_prefix(1);
            value |= static_cast<std::uint64_t>(byte & 0x7F) << shift;

            if ((byte & 0x80) == 0) {
                return true;
            }
        }

        return false;
    }

    bool fixed(std::size_t size, std::uint64_t& value)
    {
        if (data_.size() < size) {
            return false;
        }

        value = 0;

        for (std::size_t i = 0; i < size; ++i) {
            value |= static_cast<std::uint64_t>(static_cast<unsigned char>(data_[i])) << (8 * i);
        }

        data_.remove_prefix(size);
        return true;
    }

    std::string_view data_;
    bool ok_ = true;
};

class Writer {
public:
    Writer& number(std::uint32_t field, std::uint64_t value)
    {
        key(field, WireType::VARINT);
        varint(value);
        return *this;
    }

    // Strings, bytes and embedded messages.
    Writer& bytes(std::uint32_t field, std::string_view value)
    {
        key(field, WireType::BYTES);
        varint(value.size());
        out_.append(value);
        return *this;
    }

    Writer& message(std::uint32_t field, const Writer& value)
    {
        return bytes(field, value.out_);
    }

    [[nodiscard]] std::string take() noexcept
    {
        return std::move(out_);
    }

private:
    void key(std::uint32_t field, WireType type)
    {
        varint((static_cast<std::uint64_t>(field) << 3) | static_cast<std::uint64_t>(type));
    }

    void varint(std::uint64_t value)
    {
        while (value >= 0x80) {
            out_.push_back(static_cast<char>((value & 0x7F) | 0x80));
            value >>= 7;
        }

        out_.push_back(static_cast<char>(value));
    }

    std::string out_;
};

} // namespace binguschat::core::detail::protobuf
