#pragma once

#include <cstddef>

namespace scoof::quest {
    // What a QuestSink has done, besides what its client counts of sending.
    struct QuestSinkStats final {
        // Lines written to the buffer, and so handed to the client but for those dropped.
        std::size_t rows_written{0};
        // Items written as no line: refused by the buffer, as of a count beyond a LONG, or book
        // updates the book would not take, after which it waits for a snapshot.
        std::size_t rows_refused{0};
        std::size_t books_refused{0};
        // Lines dropped before they went: the client had too much waiting, or the tables were
        // not made yet and the buffer grew past its largest.
        std::size_t rows_dropped{0};
    };
}
