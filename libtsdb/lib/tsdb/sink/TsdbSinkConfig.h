#pragma once

#include <chrono>
#include <cstddef>
#include <string>

#include "tsdb/book/BookRows.h"
#include "tsdb/ddl/TableOptions.h"

namespace scoof::tsdb {
    struct TsdbSinkConfig final {
        // Before each table's name, as "demo_" for "demo_trades": a program's own tables, of
        // programs sharing a server.
        std::string table_prefix{};
        // How often what was written is handed to the client to send, and what was told of
        // failing is reported; a buffer grown past `max_buffer_bytes` is handed on at once.
        std::chrono::milliseconds flush_every = std::chrono::milliseconds(250);
        std::size_t max_buffer_bytes = 1024 * 1024;
        // The levels of a side written of each book; none, and no books, if zero.
        std::size_t book_depth = BookRows::DEFAULT_DEPTH;
        // How the tables are made, unless there are already.
        TableOptions tables{};
        // How long to wait before making the tables again, after the database refused or was not
        // there.
        std::chrono::milliseconds setup_retry = std::chrono::seconds(5);
        // How long close() waits for what is still to go.
        std::chrono::milliseconds close_wait = std::chrono::seconds(3);
    };
}
