#pragma once

#include <system_error>

#include "output/record/RecordReadErrc.h"

namespace scoof::output {
    // Why RecordReader::open() failed.
    struct RecordReadError final {
        RecordReadErrc errc = RecordReadErrc::open_failed;
        std::error_code cause{}; // the OS's, for open_failed
    };
}
