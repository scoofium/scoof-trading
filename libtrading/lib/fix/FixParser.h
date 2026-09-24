#pragma once

#include <chrono>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

#include "domain/Fixed.h"
#include "FixDetail.h"
#include "FixTags.h"

namespace scoof::fix {
    // One tag=value pair. The value points into the parsed buffer, which must outlive it.
    struct Field final {
        Tag tag;
        std::uint32_t size;
        const char* data;

        [[nodiscard]]
        constexpr std::string_view value() const noexcept {
            return {data, size};
        }

        template<std::integral T = std::int64_t>
        [[nodiscard]]
        constexpr std::optional<T> as_int() const noexcept {
            return detail::parse_int<T>(value());
        }

        [[nodiscard]]
        constexpr std::optional<char> as_char() const noexcept {
            if (size != 1) {
                return std::nullopt;
            }

            return data[0];
        }

        [[nodiscard]]
        constexpr std::optional<bool> as_bool() const noexcept {
            if (size == 1) {
                if (data[0] == 'Y') {
                    return true;
                }

                if (data[0] == 'N') {
                    return false;
                }
            }

            return std::nullopt;
        }

        // Rounds half up to `precision` digits; negative values are rejected like in Fixed.
        [[nodiscard]]
        constexpr std::optional<Fixed<>> as_decimal(const FixedPrecision precision) const noexcept {
            return Fixed<>::from(value(), precision);
        }

        [[nodiscard]]
        constexpr std::optional<std::chrono::sys_time<std::chrono::nanoseconds>> as_timestamp() const noexcept {
            return detail::parse_timestamp(value());
        }
    };

    enum class ParseStatus: std::uint8_t {
        Ok,
        // The buffer holds a valid beginning of a message; retry once more bytes arrive.
        Incomplete,
        BadBeginString,
        BadBodyLength,
        BadChecksum,
        MissingMsgType,
        BadTag,
        EmptyValue,
        BadDataLength,
        TooManyFields,
    };

    [[nodiscard]]
    constexpr std::string_view to_string(const ParseStatus status) noexcept {
        switch (status) {
            case ParseStatus::Ok: return "Ok";
            case ParseStatus::Incomplete: return "Incomplete";
            case ParseStatus::BadBeginString: return "BadBeginString";
            case ParseStatus::BadBodyLength: return "BadBodyLength";
            case ParseStatus::BadChecksum: return "BadChecksum";
            case ParseStatus::MissingMsgType: return "MissingMsgType";
            case ParseStatus::BadTag: return "BadTag";
            case ParseStatus::EmptyValue: return "EmptyValue";
            case ParseStatus::BadDataLength: return "BadDataLength";
            case ParseStatus::TooManyFields: return "TooManyFields";
        }

        return "Unknown";
    }

    struct ParseResult final {
        ParseStatus status;
        // The whole frame on success. On an error found after the frame boundaries were
        // established (checksum, fields) it is still the frame size, so the caller can
        // skip the broken message; otherwise zero.
        std::size_t consumed;

        [[nodiscard]]
        constexpr bool ok() const noexcept {
            return status == ParseStatus::Ok;
        }
    };

    struct ParseOptions final {
        bool validate_checksum = true;
        // Guards against waiting forever for a frame whose length field is garbage.
        std::uint32_t max_body_length = 1u << 20;
    };

    template<std::size_t N>
    class MessageView;

    template<std::size_t N>
    ParseResult parse(std::string_view input, MessageView<N>& message, const ParseOptions& options = {}) noexcept;

    // Zero-copy view of one parsed message: every field in wire order, 8, 9, 35 and 10
    // included, pointing into the input buffer. Holds at most N fields.
    template<std::size_t N = 256>
    class MessageView final {
        // BeginString, BodyLength, MsgType and CheckSum are always present.
        static_assert(N >= 4, "a FIX message has at least four fields");

    public:
        static constexpr std::size_t npos = static_cast<std::size_t>(-1);

        // Deliberately leaves the field array uninitialised; parse() fills it.
        MessageView() noexcept = default;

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

        [[nodiscard]]
        std::optional<std::string_view> get(const Tag tag) const noexcept {
            const Field* const field = find(tag);
            if (field == nullptr) {
                return std::nullopt;
            }

            return field->value();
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
        std::optional<std::chrono::sys_time<std::chrono::nanoseconds>> get_timestamp(const Tag tag) const noexcept {
            const Field* const field = find(tag);
            return field == nullptr ? std::nullopt : field->as_timestamp();
        }

    private:
        friend ParseResult parse<N>(std::string_view, MessageView&, const ParseOptions&) noexcept;

        std::string_view _raw;
        std::uint32_t _size = 0;
        std::uint32_t _body_length = 0;
        std::uint8_t _checksum = 0;
        Field _fields[N];
    };

    namespace detail {
        // Longest BeginString accepted; real ones are "FIX.4.4" or "FIXT.1.1".
        inline constexpr std::size_t MAX_BEGIN_STRING = 16;
        // Nine digits always fit in 32 bits.
        inline constexpr std::size_t MAX_LENGTH_DIGITS = 9;

        // True when [cursor, end) could still grow into `expected`.
        [[nodiscard]]
        constexpr bool is_prefix_of(const char* const cursor, const char* const end, const std::string_view expected) noexcept {
            return expected.starts_with(std::string_view(cursor, static_cast<std::size_t>(end - cursor)));
        }
    }

    // Parses the message at the start of `input`. Nothing is copied or allocated: the
    // view refers to `input`, so the buffer has to outlive every use of `message`.
    template<std::size_t N>
    ParseResult parse(const std::string_view input, MessageView<N>& message, const ParseOptions& options) noexcept {
        using scoof::detail::digit_of;
        using scoof::detail::is_digit;

        const char* const begin = input.data();
        const char* const end = begin + input.size();

        // 8=BeginString<SOH>
        if (end - begin < 2) {
            return {detail::is_prefix_of(begin, end, "8=") ? ParseStatus::Incomplete : ParseStatus::BadBeginString, 0};
        }

        if (begin[0] != '8' || begin[1] != '=') {
            return {ParseStatus::BadBeginString, 0};
        }

        const char* const begin_string = begin + 2;
        const std::size_t available = static_cast<std::size_t>(end - begin_string);
        const char* const begin_string_limit = available > detail::MAX_BEGIN_STRING
            ? begin_string + detail::MAX_BEGIN_STRING + 1
            : end;

        const char* const begin_string_end = detail::find_soh(begin_string, begin_string_limit);
        if (begin_string_end == begin_string_limit) {
            return {available <= detail::MAX_BEGIN_STRING ? ParseStatus::Incomplete : ParseStatus::BadBeginString, 0};
        }

        if (begin_string_end == begin_string) {
            return {ParseStatus::BadBeginString, 0};
        }

        // 9=BodyLength<SOH>
        const char* cursor = begin_string_end + 1;
        if (end - cursor < 2) {
            return {detail::is_prefix_of(cursor, end, "9=") ? ParseStatus::Incomplete : ParseStatus::BadBodyLength, 0};
        }

        if (cursor[0] != '9' || cursor[1] != '=') {
            return {ParseStatus::BadBodyLength, 0};
        }

        cursor += 2;
        const char* const length_digits = cursor;
        std::uint32_t body_length = 0;
        for (; cursor != end && is_digit(*cursor); ++cursor) {
            if (static_cast<std::size_t>(cursor - length_digits) == detail::MAX_LENGTH_DIGITS) {
                return {ParseStatus::BadBodyLength, 0};
            }

            body_length = body_length * 10 + static_cast<std::uint32_t>(digit_of(*cursor));
        }

        if (cursor == end) {
            return {ParseStatus::Incomplete, 0};
        }

        if (cursor == length_digits || *cursor != SOH || body_length > options.max_body_length) {
            return {ParseStatus::BadBodyLength, 0};
        }

        const char* const length_digits_end = cursor;
        const char* const body = cursor + 1;
        if (static_cast<std::size_t>(end - body) < body_length + TRAILER_SIZE) {
            return {ParseStatus::Incomplete, 0};
        }

        // The body length is only trusted when it lands exactly on the trailer.
        const char* const body_end = body + body_length;
        if (body_end[-1] != SOH || body_end[0] != '1' || body_end[1] != '0' || body_end[2] != '=') {
            return {ParseStatus::BadBodyLength, 0};
        }

        const std::size_t frame_size = static_cast<std::size_t>(body_end + TRAILER_SIZE - begin);

        std::uint32_t declared_checksum = 0;
        if (!detail::read_fixed_digits(body_end + 3, 3, declared_checksum) || declared_checksum > 255 || body_end[6] != SOH) {
            return {ParseStatus::BadChecksum, frame_size};
        }

        if (options.validate_checksum && detail::checksum(begin, body_end) != declared_checksum) {
            return {ParseStatus::BadChecksum, frame_size};
        }

        Field* const fields = message._fields;
        fields[0] = Field{tag::BeginString, static_cast<std::uint32_t>(begin_string_end - begin_string), begin_string};
        fields[1] = Field{tag::BodyLength, static_cast<std::uint32_t>(length_digits_end - length_digits), length_digits};
        std::size_t count = 2;

        // Set right after a length field, to the tag whose value that length describes.
        Tag data_tag = 0;
        std::uint32_t data_length = 0;

        cursor = body;
        while (cursor != body_end) {
            // Tags are positive integers without leading zeros. The walk cannot run past
            // body_end because the body is known to end with SOH.
            const char* const tag_begin = cursor;
            if (*cursor == '0') {
                return {ParseStatus::BadTag, frame_size};
            }

            Tag field_tag = 0;
            for (; is_digit(*cursor); ++cursor) {
                field_tag = field_tag * 10 + static_cast<Tag>(digit_of(*cursor));
            }

            const std::size_t tag_digits = static_cast<std::size_t>(cursor - tag_begin);
            if (tag_digits == 0 || tag_digits > detail::MAX_LENGTH_DIGITS || *cursor != '=') {
                return {ParseStatus::BadTag, frame_size};
            }

            const char* const value = ++cursor;
            const char* value_end;
            if (field_tag == data_tag && data_tag != 0) {
                if (static_cast<std::size_t>(body_end - value) <= data_length || value[data_length] != SOH) {
                    return {ParseStatus::BadDataLength, frame_size};
                }

                value_end = value + data_length;
            } else {
                value_end = detail::find_soh(value, body_end);
            }

            if (value_end == value) {
                return {ParseStatus::EmptyValue, frame_size};
            }

            if (count == N) {
                return {ParseStatus::TooManyFields, frame_size};
            }

            const auto value_size = static_cast<std::uint32_t>(value_end - value);
            fields[count++] = Field{field_tag, value_size, value};

            data_tag = detail::data_tag_for(field_tag);
            if (data_tag != 0) {
                const std::optional<std::uint32_t> length = detail::parse_int<std::uint32_t>(std::string_view(value, value_size));
                if (!length.has_value()) {
                    return {ParseStatus::BadDataLength, frame_size};
                }

                data_length = *length;
            }

            cursor = value_end + 1;
        }

        if (count < 3 || fields[2].tag != tag::MsgType) {
            return {ParseStatus::MissingMsgType, frame_size};
        }

        if (count == N) {
            return {ParseStatus::TooManyFields, frame_size};
        }

        fields[count++] = Field{tag::CheckSum, 3, body_end + 3};

        message._raw = std::string_view(begin, frame_size);
        message._size = static_cast<std::uint32_t>(count);
        message._body_length = body_length;
        message._checksum = static_cast<std::uint8_t>(declared_checksum);
        return {ParseStatus::Ok, frame_size};
    }
}
