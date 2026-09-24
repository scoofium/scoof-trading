#pragma once

#include <array>
#include <chrono>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <span>
#include <string_view>

#include "domain/Fixed.h"
#include "FixDetail.h"
#include "FixTags.h"

namespace scoof::fix {
    // A decimal given as an integer count of 10^-precision units: {12345, 2} is 123.45.
    struct Decimal final {
        std::uint64_t magnitude;
        FixedPrecision precision;
        bool negative = false;
    };

    namespace detail {
        // Upper bound on the encoded size of a value, and the encoder itself. An encoder
        // returns the end of what it wrote, or nullptr for a value FIX cannot express.
        // bool and the integers go through constrained templates so that a string literal
        // never decays into a pointer and converts to bool ahead of std::string_view.

        [[nodiscard]]
        constexpr std::size_t max_size(const std::string_view value) noexcept {
            return value.size();
        }

        inline char* encode(char* const out, const std::string_view value) noexcept {
            std::memcpy(out, value.data(), value.size());
            return out + value.size();
        }

        [[nodiscard]]
        constexpr std::size_t max_size(char) noexcept {
            return 1;
        }

        constexpr char* encode(char* const out, const char value) noexcept {
            *out = value;
            return out + 1;
        }

        template<std::same_as<bool> B>
        [[nodiscard]]
        constexpr std::size_t max_size(B) noexcept {
            return 1;
        }

        template<std::same_as<bool> B>
        constexpr char* encode(char* const out, const B value) noexcept {
            *out = value ? 'Y' : 'N';
            return out + 1;
        }

        template<typename T>
        concept Integer = std::integral<T> && !std::same_as<T, bool> && !std::same_as<T, char>;

        template<Integer T>
        [[nodiscard]]
        constexpr std::size_t max_size(T) noexcept {
            // Twenty digits cover any 64-bit magnitude, plus one for the sign.
            return 21;
        }

        template<Integer T>
        constexpr char* encode(char* out, const T value) noexcept {
            if constexpr (std::is_signed_v<T>) {
                if (value < 0) {
                    *out++ = '-';
                    // Negate in the unsigned domain so the minimum value does not overflow.
                    return write_uint(out, 0ull - static_cast<std::uint64_t>(value));
                }
            }

            return write_uint(out, static_cast<std::uint64_t>(value));
        }

        [[nodiscard]]
        constexpr std::size_t max_size(const Decimal value) noexcept {
            return 22 + value.precision;
        }

        constexpr char* encode(char* out, const Decimal value) noexcept {
            if (value.precision >= std::size(scoof::detail::POW10_U64)) {
                return nullptr;
            }

            if (value.negative && value.magnitude != 0) {
                *out++ = '-';
            }

            if (value.precision == 0) {
                return write_uint(out, value.magnitude);
            }

            const std::uint64_t scale = scoof::detail::POW10_U64[value.precision];
            out = write_uint(out, value.magnitude / scale);
            *out++ = '.';
            write_digits_backwards(out + value.precision, value.magnitude % scale, value.precision);
            return out + value.precision;
        }

        template<FixedPrecision P> requires (P != DYNAMIC_PRECISION)
        [[nodiscard]]
        constexpr std::size_t max_size(const Fixed<P>& value) noexcept {
            return max_size(Decimal{value.raw(), P});
        }

        template<FixedPrecision P> requires (P != DYNAMIC_PRECISION)
        constexpr char* encode(char* const out, const Fixed<P>& value) noexcept {
            return encode(out, Decimal{value.raw(), P});
        }

        template<typename D>
        [[nodiscard]]
        constexpr std::size_t max_size(std::chrono::sys_time<D>) noexcept {
            return TIMESTAMP_SIZE<D>;
        }

        template<typename D>
        constexpr char* encode(char* const out, const std::chrono::sys_time<D> value) noexcept {
            return write_timestamp(out, value);
        }

        // "TAG=" spelled out at compile time, so writing a known tag is one small copy.
        template<Tag TAG>
        struct TagPrefix final {
            static constexpr std::uint32_t size = count_digits(TAG) + 1;

            static constexpr std::array<char, size> text = [] {
                std::array<char, size> result{};
                write_digits_backwards(result.data() + size - 1, TAG, size - 1);
                result[size - 1] = '=';
                return result;
            }();
        };
    }

    template<typename T>
    concept Encodable = requires(char* out, const T& value) {
        { detail::max_size(value) } -> std::same_as<std::size_t>;
        { detail::encode(out, value) } -> std::same_as<char*>;
    };

    // Serialises messages into a caller-owned buffer without allocating.
    //
    // The body is written first, starting after a gap sized for the largest possible
    // header. finish() then writes 8= and 9= backwards into the gap so the header ends
    // right where the body starts, and appends the checksum. The message therefore
    // usually starts a few bytes into the buffer; use the view finish() returns.
    //
    // Running out of room, or a value FIX cannot express, makes the writer fail: later
    // calls are ignored and finish() returns nothing until begin() starts over.
    class Writer final {
    public:
        static constexpr std::size_t MAX_BEGIN_STRING = 16;

        // A BeginString longer than MAX_BEGIN_STRING, or a buffer too small for even an
        // empty message, leaves the writer permanently failed.
        Writer(const std::span<char> buffer, const std::string_view begin_string) noexcept:
            _prefix{},
            _prefix_size(0),
            _limit(buffer.data() + buffer.size()),
            _body(nullptr),
            _cursor(nullptr),
            _failed(true) {
            if (begin_string.size() > MAX_BEGIN_STRING) {
                return;
            }

            // The fixed part of the header, "8=<begin>|9=", is copied in one go by finish().
            char* prefix = _prefix;
            *prefix++ = '8';
            *prefix++ = '=';
            std::memcpy(prefix, begin_string.data(), begin_string.size());
            prefix += begin_string.size();
            *prefix++ = SOH;
            *prefix++ = '9';
            *prefix++ = '=';
            _prefix_size = static_cast<std::uint8_t>(prefix - _prefix);

            // The body length never needs more digits than the buffer size has.
            const std::size_t header = _prefix_size + detail::count_digits(buffer.size()) + 1;
            if (header + TRAILER_SIZE <= buffer.size()) {
                _body = buffer.data() + header;
                _cursor = _body;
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
            if (!reserve(detail::count_digits(tag) + 1 + detail::max_size(value) + 1)) {
                return *this;
            }

            _cursor = detail::write_uint(_cursor, tag);
            *_cursor++ = '=';
            return put(value);
        }

        // Same as the runtime-tag overload, with the tag and '=' baked in at compile time.
        template<Tag TAG, Encodable T>
        Writer& add(const T& value) noexcept {
            using Prefix = detail::TagPrefix<TAG>;
            if (!reserve(Prefix::size + detail::max_size(value) + 1)) {
                return *this;
            }

            std::memcpy(_cursor, Prefix::text.data(), Prefix::size);
            _cursor += Prefix::size;
            return put(value);
        }

        // A length field followed by its data field; the data may contain SOH.
        Writer& add_data(const Tag length_tag, const Tag data_tag, const std::string_view data) noexcept {
            add(length_tag, data.size());
            return add(data_tag, data);
        }

        // The finished message, valid until the next begin(), or nothing if the writer failed.
        [[nodiscard]]
        std::optional<std::string_view> finish() noexcept {
            if (_failed || static_cast<std::size_t>(_limit - _cursor) < TRAILER_SIZE) {
                _failed = true;
                return std::nullopt;
            }

            const auto body_length = static_cast<std::uint64_t>(_cursor - _body);
            const std::uint32_t length_digits = detail::count_digits(body_length);

            char* start = _body;
            *--start = SOH;
            start -= length_digits;
            detail::write_digits_backwards(start + length_digits, body_length, length_digits);
            start -= _prefix_size;
            std::memcpy(start, _prefix, _prefix_size);

            const std::uint8_t sum = detail::checksum(start, _cursor);
            char* trailer = _cursor;
            trailer[0] = '1';
            trailer[1] = '0';
            trailer[2] = '=';
            detail::write_digits_backwards(trailer + 6, sum, 3);
            trailer[6] = SOH;

            // Finishing twice must not append a second trailer.
            _failed = true;
            return std::string_view(start, static_cast<std::size_t>(trailer + TRAILER_SIZE - start));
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
        Writer& put(const T& value) noexcept {
            char* const end = detail::encode(_cursor, value);
            if (end == nullptr) {
                _failed = true;
                return *this;
            }

            *end = SOH;
            _cursor = end + 1;
            return *this;
        }

        char _prefix[2 + MAX_BEGIN_STRING + 1 + 2];
        std::uint8_t _prefix_size;
        char* _limit;
        char* _body;
        char* _cursor;
        bool _failed;
    };
}
