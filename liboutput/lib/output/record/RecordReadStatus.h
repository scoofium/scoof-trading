#pragma once

#include <cstdint>
#include <string_view>

namespace scoof::output {
    // Where a RecordReader is in its file.
    enum class RecordReadStatus: std::uint8_t {
        Reading,   // records may follow
        Ended,     // after the last record, at the end of the file
        Truncated, // the file ends inside a record, as when its writer stopped mid-write, or
                   // could not be read further; the records before it were whole
        Corrupt,   // a record's length is beyond any record's, so the file is not as written
    };

    // Its name, for saying how a replay ended.
    [[nodiscard]]
    constexpr std::string_view to_string(const RecordReadStatus status) noexcept {
        switch (status) {
            case RecordReadStatus::Reading:   return "reading";
            case RecordReadStatus::Ended:     return "ended";
            case RecordReadStatus::Truncated: return "truncated";
            case RecordReadStatus::Corrupt:   return "corrupt";
        }
        return "?";
    }
}
