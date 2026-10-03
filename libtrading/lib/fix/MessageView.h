#pragma once

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

#include "decimal/Fixed.h"
#include "Field.h"
#include "Tags.h"
#include "Timestamp.h"

namespace scoof::fix {
    class Parser;

    // Zero-copy view of one parsed message: every field in wire order, 8, 9, 35 and 10
    // included, pointing into the parsed buffer. Holds at most N fields.
    template<std::size_t N = 256>
    class MessageView final {
        static_assert(N >= 4, "BeginString, BodyLength, MsgType and CheckSum are always present");

    public:
        static constexpr std::size_t npos = static_cast<std::size_t>(-1);

        [[nodiscard]]
        std::string_view raw() const noexcept {
            return _raw;
        }

        [[nodiscard]]
        std::string_view begin_string() const noexcept {
            return _fields[0].value();
        }

        [[nodiscard]]
        std::uint32_t body_length() const noexcept {
            return _body_length;
        }

        [[nodiscard]]
        std::string_view msg_type() const noexcept {
            return _fields[2].value();
        }

        [[nodiscard]]
        std::uint8_t checksum() const noexcept {
            return _checksum;
        }

        [[nodiscard]]
        std::size_t size() const noexcept {
            return _size;
        }

        [[nodiscard]]
        static constexpr std::size_t capacity() noexcept {
            return N;
        }

        [[nodiscard]]
        const Field& operator[](const std::size_t index) const noexcept {
            return _fields[index];
        }

        [[nodiscard]]
        const Field* begin() const noexcept {
            return _fields;
        }

        [[nodiscard]]
        const Field* end() const noexcept {
            return _fields + _size;
        }

        // Index of the first field with `tag` at or after `from`, or npos. Walking a
        // repeating group is a chain of these calls.
        [[nodiscard]]
        std::size_t find_index(const Tag tag, std::size_t from = 0) const noexcept {
            for (; from < _size; ++from) {
                if (_fields[from].tag == tag) {
                    return from;
                }
            }

            return npos;
        }

        [[nodiscard]]
        const Field* find(const Tag tag) const noexcept {
            const std::size_t index = find_index(tag);
            return index == npos ? nullptr : &_fields[index];
        }

        [[nodiscard]]
        bool contains(const Tag tag) const noexcept {
            return find(tag) != nullptr;
        }

        // The typed getters below give nothing both for a missing field and for one
        // whose value does not convert.

        [[nodiscard]]
        std::optional<std::string_view> get(const Tag tag) const noexcept {
            const Field* const field = find(tag);
            return field == nullptr ? std::nullopt : std::optional(field->value());
        }

        template<std::integral T = std::int64_t>
        [[nodiscard]]
        std::optional<T> get_int(const Tag tag) const noexcept {
            const Field* const field = find(tag);
            return field == nullptr ? std::nullopt : field->as_int<T>();
        }

        [[nodiscard]]
        std::optional<char> get_char(const Tag tag) const noexcept {
            const Field* const field = find(tag);
            return field == nullptr ? std::nullopt : field->as_char();
        }

        [[nodiscard]]
        std::optional<bool> get_bool(const Tag tag) const noexcept {
            const Field* const field = find(tag);
            return field == nullptr ? std::nullopt : field->as_bool();
        }

        [[nodiscard]]
        std::optional<Fixed<>> get_decimal(const Tag tag, const FixedPrecision precision) const noexcept {
            const Field* const field = find(tag);
            return field == nullptr ? std::nullopt : field->as_decimal(precision);
        }

        [[nodiscard]]
        std::optional<Timestamp> get_timestamp(const Tag tag) const noexcept {
            const Field* const field = find(tag);
            return field == nullptr ? std::nullopt : field->as_timestamp();
        }

    private:
        friend class Parser;

        std::string_view _raw;
        std::uint32_t _size = 0;
        std::uint32_t _body_length = 0;
        std::uint8_t _checksum = 0;
        // Left uninitialised on purpose: the parser fills it, and only the first _size count.
        Field _fields[N];
    };
}
