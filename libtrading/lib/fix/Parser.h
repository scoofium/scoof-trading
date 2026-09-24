#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

#include "Field.h"
#include "Integer.h"
#include "MessageView.h"
#include "ParseResult.h"
#include "Tags.h"
#include "Wire.h"

namespace scoof::fix {
    struct ParseOptions final {
        bool validate_checksum = true;
        // Guards against waiting forever for a message whose length field is garbage.
        std::uint32_t max_body_length = 1u << 20;
    };

    // Parses one message at a time from the start of a buffer. Nothing is copied or
    // allocated: the MessageView points into the input, which must outlive it.
    //
    // Parsing runs in two steps. The frame step finds the message boundaries from the
    // header and trailer and checks the checksum; the field step splits the body.
    class Parser final {
    public:
        explicit Parser(const ParseOptions options = {}) noexcept:
            _options(options) {}

        template<std::size_t N>
        ParseResult parse(const std::string_view input, MessageView<N>& message) const noexcept {
            Frame frame;
            ParseStatus status = read_frame(input, frame);
            if (status == ParseStatus::Ok) {
                status = read_fields(frame, message);
            }

            return {status, frame.raw.size()};
        }

    private:
        // Where the parts of one message sit in the input.
        struct Frame final {
            // The whole message; empty until the trailer has been located.
            std::string_view raw;
            std::string_view begin_string;
            std::string_view body_length_text;
            std::string_view body;
            std::string_view checksum_text;
            std::uint8_t checksum = 0;
        };

        // Nine digits always fit in 32 bits, for both tags and the body length.
        static constexpr std::size_t MAX_NUMBER_DIGITS = 9;

        ParseStatus read_frame(const std::string_view input, Frame& frame) const noexcept {
            ParseStatus status = read_header_field(input, "8=", MAX_BEGIN_STRING, ParseStatus::BadBeginString, frame.begin_string);
            if (status != ParseStatus::Ok) {
                return status;
            }

            const std::size_t length_offset = 2 + frame.begin_string.size() + 1;
            status = read_header_field(input.substr(length_offset), "9=", MAX_NUMBER_DIGITS, ParseStatus::BadBodyLength, frame.body_length_text);
            if (status != ParseStatus::Ok) {
                return status;
            }

            const std::optional<std::uint32_t> body_length = parse_int<std::uint32_t>(frame.body_length_text);
            if (!body_length.has_value() || *body_length > _options.max_body_length) {
                return ParseStatus::BadBodyLength;
            }

            const std::size_t body_offset = length_offset + 2 + frame.body_length_text.size() + 1;
            const std::size_t size = body_offset + *body_length + TRAILER_SIZE;
            if (input.size() < size) {
                return ParseStatus::Incomplete;
            }

            // The body length is only trusted when it lands exactly on the trailer.
            const std::string_view trailer = input.substr(body_offset + *body_length, TRAILER_SIZE);
            if (input[body_offset + *body_length - 1] != SOH || !trailer.starts_with("10=")) {
                return ParseStatus::BadBodyLength;
            }

            frame.raw = input.substr(0, size);
            frame.body = input.substr(body_offset, *body_length);
            frame.checksum_text = trailer.substr(3, 3);

            std::uint32_t declared = 0;
            if (!read_padded(frame.checksum_text.data(), 3, declared) || declared > 255 || trailer[6] != SOH) {
                return ParseStatus::BadChecksum;
            }

            frame.checksum = static_cast<std::uint8_t>(declared);
            if (_options.validate_checksum && checksum(input.data(), trailer.data()) != frame.checksum) {
                return ParseStatus::BadChecksum;
            }

            return ParseStatus::Ok;
        }

        // Reads "<prefix><value><SOH>" from the start of `input`, with a value of one to
        // `max_size` bytes. Input that could still grow into such a field is Incomplete.
        static ParseStatus read_header_field(const std::string_view input, const std::string_view prefix, const std::size_t max_size,
                                             const ParseStatus bad, std::string_view& value) noexcept {
            if (!input.starts_with(prefix)) {
                return prefix.starts_with(input) ? ParseStatus::Incomplete : bad;
            }

            // One byte past the longest value is where its SOH would be at the latest.
            const std::string_view window = input.substr(prefix.size(), max_size + 1);
            const char* const soh = find_soh(window.data(), window.data() + window.size());
            const auto length = static_cast<std::size_t>(soh - window.data());
            if (length == window.size()) {
                return window.size() <= max_size ? ParseStatus::Incomplete : bad;
            }

            if (length == 0) {
                return bad;
            }

            value = window.substr(0, length);
            return ParseStatus::Ok;
        }

        template<std::size_t N>
        static ParseStatus read_fields(const Frame& frame, MessageView<N>& message) noexcept {
            std::size_t count = 0;
            const auto push = [&](const Tag tag, const std::string_view value) noexcept {
                if (count == N) {
                    return false;
                }

                message._fields[count++] = Field{tag, static_cast<std::uint32_t>(value.size()), value.data()};
                return true;
            };

            push(tag::BeginString, frame.begin_string);
            push(tag::BodyLength, frame.body_length_text);

            // Set right after a length field, to the tag whose value that length describes.
            Tag data_tag = 0;
            std::uint32_t data_length = 0;

            const char* cursor = frame.body.data();
            const char* const end = cursor + frame.body.size();
            while (cursor != end) {
                Tag field_tag = 0;
                if (!read_tag(cursor, field_tag)) {
                    return ParseStatus::BadTag;
                }

                const char* const value = cursor;
                const char* value_end;
                if (field_tag == data_tag && data_tag != 0) {
                    // A data field is exactly as long as announced, whatever bytes it holds.
                    if (static_cast<std::size_t>(end - value) <= data_length || value[data_length] != SOH) {
                        return ParseStatus::BadDataLength;
                    }

                    value_end = value + data_length;
                } else {
                    value_end = find_soh(value, end);
                }

                if (value_end == value) {
                    return ParseStatus::EmptyValue;
                }

                const std::string_view text(value, static_cast<std::size_t>(value_end - value));
                if (!push(field_tag, text)) {
                    return ParseStatus::TooManyFields;
                }

                data_tag = data_tag_for(field_tag);
                if (data_tag != 0) {
                    const std::optional<std::uint32_t> length = parse_int<std::uint32_t>(text);
                    if (!length.has_value()) {
                        return ParseStatus::BadDataLength;
                    }

                    data_length = *length;
                }

                cursor = value_end + 1;
            }

            if (count < 3 || message._fields[2].tag != tag::MsgType) {
                return ParseStatus::MissingMsgType;
            }

            if (!push(tag::CheckSum, frame.checksum_text)) {
                return ParseStatus::TooManyFields;
            }

            message._raw = frame.raw;
            message._size = static_cast<std::uint32_t>(count);
            message._body_length = static_cast<std::uint32_t>(frame.body.size());
            message._checksum = frame.checksum;
            return ParseStatus::Ok;
        }

        // Reads "<tag>=" and leaves the cursor on the value. Tags are positive integers
        // without leading zeros. The scan cannot leave the body, which ends with SOH.
        static bool read_tag(const char*& cursor, Tag& tag) noexcept {
            const char* const first = cursor;
            if (*cursor == '0') {
                return false;
            }

            Tag value = 0;
            for (; detail::is_digit(*cursor); ++cursor) {
                value = value * 10 + static_cast<Tag>(detail::digit_of(*cursor));
            }

            const auto digits = static_cast<std::size_t>(cursor - first);
            if (digits == 0 || digits > MAX_NUMBER_DIGITS || *cursor != '=') {
                return false;
            }

            ++cursor;
            tag = value;
            return true;
        }

        ParseOptions _options;
    };
}
