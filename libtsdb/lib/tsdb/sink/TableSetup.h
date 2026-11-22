#pragma once

#include <chrono>
#include <cstddef>
#include <expected>
#include <functional>
#include <memory>
#include <vector>

#include "connect/io/IOContext.h"
#include "connect/io/Timer.h"
#include "output/report/Reporter.h"
#include "tsdb/backend/TableError.h"
#include "tsdb/backend/TableMaker.h"
#include "tsdb/table/TableSchema.h"

namespace scoof::tsdb {
    // Makes the tables, a table at a time, through a backend's TableMaker, each kept as it is if
    // the database has it already. Once all are made, `on_ready` is called, once. A table not
    // made, refused or of a database not there, is told to the reporter, once, and tried again
    // after `retry`, the rest after it, until they are made or the setup is destroyed.
    //
    // On the context's thread: the maker's, whose answers it is called back with. `reporter`
    // must outlive it.
    class TableSetup final {
    public:
        TableSetup(const io::IOContext& context, std::unique_ptr<TableMaker> maker, std::vector<TableSchema> tables, output::Reporter& reporter,
                   std::chrono::milliseconds retry, std::move_only_function<void()> on_ready);

        TableSetup(const TableSetup&) = delete;
        TableSetup& operator=(const TableSetup&) = delete;
        TableSetup(TableSetup&&) = delete;
        TableSetup& operator=(TableSetup&&) = delete;

        [[nodiscard]]
        bool done() const noexcept {
            return _next == _tables.size();
        }

    private:
        void make();
        void on_answer(const std::expected<void, TableError>& made);

        const io::IOContext& _context;
        std::unique_ptr<TableMaker> _maker;
        std::vector<TableSchema> _tables;
        output::Reporter& _reporter;
        std::chrono::milliseconds _retry;
        std::move_only_function<void()> _on_ready;
        std::size_t _next{0};
        bool _told{false};
        io::Timer _timer;
    };
}
