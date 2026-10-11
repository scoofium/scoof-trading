#pragma once

#include <cstdint>

namespace scoof::output {
    enum class RecordReadErrc: std::uint8_t {
        open_failed,         // the file could not be opened
        not_a_record_file,   // it does not start with a record file's header
        unsupported_version, // a version this reader does not know
    };
}
