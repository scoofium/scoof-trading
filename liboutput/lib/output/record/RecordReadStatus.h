#pragma once

#include <cstdint>

namespace scoof::output {
    // Where a RecordReader is in its file.
    enum class RecordReadStatus: std::uint8_t {
        Reading,   // records may follow
        Ended,     // after the last record, at the end of the file
        Truncated, // the file ends inside a record, as when its writer stopped mid-write, or
                   // could not be read further; the records before it were whole
        Corrupt,   // a record's length is beyond any record's, so the file is not as written
    };
}
