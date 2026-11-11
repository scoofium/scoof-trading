#pragma once

namespace scoof::inspector {
    // How much a file's report says, beyond its rows, its instrument and its columns.
    struct ReportDetail final {
        // What each column costs: its bytes, before and after compression, its encodings.
        bool columns = false;
        // The metadata's values as they are, Arrow's schema too, which is long and of no use
        // to read; else only its size is said.
        bool raw = false;
    };
}
