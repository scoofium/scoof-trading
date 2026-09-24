#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace scoof::fix {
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
        // The size of the message on success. After an error found once the message
        // boundaries were known (checksum, fields) it is still that size, so the caller
        // can skip the broken message; otherwise zero.
        std::size_t consumed;

        [[nodiscard]]
        constexpr bool ok() const noexcept {
            return status == ParseStatus::Ok;
        }
    };
}
