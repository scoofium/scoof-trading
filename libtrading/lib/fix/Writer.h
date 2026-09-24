#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <span>
#include <string_view>

#include "Encoding.h"
#include "Integer.h"
#include "Tags.h"
#include "Wire.h"

namespace scoof::fix {
    // Serialises messages into a caller-owned buffer without allocating.
    //
    // The body is written first, after a gap sized for the longest possible header.
    // finish() then fills the end of that gap with "8=...|9=...|" so the header meets
    // the body, and appends the checksum. The message therefore usually starts a few
    // bytes into the buffer; use the view finish() returns.
    //
    // Running out of room, or a value FIX cannot express, makes the writer fail: later
    // calls are ignored and finish() returns nothing until begin() starts over.
    class Writer final {
    public:
        // A BeginString longer than MAX_BEGIN_STRING, or a buffer too small for even an
        // empty message, leaves the writer permanently failed.
        Writer(const std::span<char> buffer, const std::string_view begin_string) noexcept:
            _limit(buffer.data() + buffer.size()) {
            if (begin_string.size() > MAX_BEGIN_STRING) {
                return;
            }

            // "8=<begin>|9=" never changes, so finish() copies it in one go.
            char* prefix = _header_prefix;
            prefix = encode(prefix, "8=");
            prefix = encode(prefix, begin_string);
            *prefix++ = SOH;
            prefix = encode(prefix, "9=");
            _header_prefix_size = static_cast<std::size_t>(prefix - _header_prefix);

            // The body length never has more digits than the buffer size.
            const std::size_t header_gap = _header_prefix_size + count_digits(buffer.size()) + 1;
            if (header_gap + TRAILER_SIZE <= buffer.size()) {
                _body = buffer.data() + header_gap;
            }
        }

        // Starts a new message, dropping any unfinished one. MsgType is the first body field.
        Writer& begin(const std::string_view msg_type) noexcept {
            _cursor = _body;
            _failed = _body == nullptr;
            return add<tag::MsgType>(msg_type);
        }

        template<Encodable T>
        Writer& add(const Tag tag, const T& value) noexcept {
            if (reserve(count_digits(tag) + 1 + encoded_size(value) + 1)) {
                _cursor = write_uint(_cursor, tag);
                *_cursor++ = '=';
                put(value);
            }

            return *this;
        }

        // Same as the runtime-tag overload, with "TAG=" prepared at compile time.
        template<Tag TAG, Encodable T>
        Writer& add(const T& value) noexcept {
            constexpr auto& prefix = TAG_PREFIX<TAG>;
            if (reserve(prefix.size() + encoded_size(value) + 1)) {
                std::memcpy(_cursor, prefix.data(), prefix.size());
                _cursor += prefix.size();
                put(value);
            }

            return *this;
        }

        // A length field followed by its data field; the data may contain SOH.
        Writer& add_data(const Tag length_tag, const Tag data_tag, const std::string_view data) noexcept {
            add(length_tag, data.size());
            return add(data_tag, data);
        }

        // The finished message, valid until the next begin(), or nothing if the writer failed.
        [[nodiscard]]
        std::optional<std::string_view> finish() noexcept {
            if (!reserve(TRAILER_SIZE)) {
                return std::nullopt;
            }

            const auto body_length = static_cast<std::uint64_t>(_cursor - _body);
            const std::uint32_t length_digits = count_digits(body_length);
            char* const start = _body - _header_prefix_size - length_digits - 1;

            char* header = start;
            std::memcpy(header, _header_prefix, _header_prefix_size);
            header = write_padded(header + _header_prefix_size, body_length, length_digits);
            *header = SOH;

            const std::uint8_t sum = checksum(start, _cursor);
            _cursor = encode(_cursor, "10=");
            _cursor = write_padded(_cursor, sum, 3);
            *_cursor++ = SOH;

            // Finishing twice must not append a second trailer.
            _failed = true;
            return std::string_view(start, static_cast<std::size_t>(_cursor - start));
        }

        [[nodiscard]]
        bool failed() const noexcept {
            return _failed;
        }

    private:
        [[nodiscard]]
        bool reserve(const std::size_t bytes) noexcept {
            if (_failed || static_cast<std::size_t>(_limit - _cursor) < bytes) {
                _failed = true;
                return false;
            }

            return true;
        }

        template<typename T>
        void put(const T& value) noexcept {
            char* const end = encode(_cursor, value);
            if (end == nullptr) {
                _failed = true;
                return;
            }

            *end = SOH;
            _cursor = end + 1;
        }

        char _header_prefix[2 + MAX_BEGIN_STRING + 1 + 2] = {};
        std::size_t _header_prefix_size = 0;
        char* _limit;
        char* _body = nullptr;
        char* _cursor = nullptr;
        bool _failed = true;
    };
}
