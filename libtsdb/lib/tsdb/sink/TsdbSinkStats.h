#pragma once

#include <cstddef>

namespace scoof::tsdb {
    // What a TsdbSink has done, besides what its client counts of sending.
    struct TsdbSinkStats final {
        // Lines written to the buffer, and so handed to the client but for those dropped.
        std::size_t rows_written{0};
        // Items written as no line: refused by the buffer, as of a count beyond a LONG; book
        // updates the book would not take, after which it waits for a snapshot; and stale ones,
        // sent again or late, which the book goes on after.
        std::size_t rows_refused{0};
        std::size_t books_refused{0};
        std::size_t books_stale{0};
        // Lines dropped before they went: the client had too much waiting, or the tables were
        // not made yet and the buffer grew past its largest.
        std::size_t rows_dropped{0};
    };
}
