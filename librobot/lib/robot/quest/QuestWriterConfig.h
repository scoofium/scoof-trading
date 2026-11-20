#pragma once

#include <chrono>
#include <cstddef>
#include <string>

#include "quest/book/BookRows.h"
#include "quest/ddl/TableOptions.h"

namespace scoof::robot {
    struct QuestWriterConfig final {
        // Before each table's name, as "demo_" for "demo_trades": a robot's own tables, of robots
        // sharing a server.
        std::string table_prefix{};
        // How often what was written is handed to the client to send, and what was told of
        // failing is reported; a buffer grown past `max_buffer_bytes` is handed on at once.
        std::chrono::milliseconds flush_every = std::chrono::milliseconds(250);
        std::size_t max_buffer_bytes = 1024 * 1024;
        // How often every position known is written, valued at the market, besides each time a
        // fill or the venue moves it; never if zero.
        std::chrono::milliseconds positions_every = std::chrono::seconds(5);
        // The levels of a side written of each book; none, and no books, if zero.
        std::size_t book_depth = quest::BookRows::DEFAULT_DEPTH;
        // How the tables are made, unless there are already.
        quest::TableOptions tables{};
        // How long to wait before making the tables again, after QuestDB refused or was not there.
        std::chrono::milliseconds setup_retry = std::chrono::seconds(5);
    };
}
