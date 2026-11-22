#pragma once

#include <expected>
#include <functional>

#include "tsdb/backend/TableError.h"
#include "tsdb/table/TableSchema.h"

namespace scoof::tsdb {
    // What makes a database's tables, as its DDL says, a TsdbBackend's own; TableSetup asks it for
    // one table at a time, and tries again as it says.
    //
    // On the home loop's thread, the one it was made on.
    class TableMaker {
    public:
        // Called once with whether the table is there now: made, or there already.
        using Done = std::move_only_function<void(std::expected<void, TableError>)>;

        virtual ~TableMaker() = default;

        // Makes `table` unless the database has it already, and calls `done`, from the home loop,
        // never from inside make(); destroyed, it calls nothing back. One at a time: the next is
        // asked for once `done` is called.
        virtual void make(const TableSchema& table, Done done) = 0;

    protected:
        TableMaker() = default;
        TableMaker(const TableMaker&) = default;
        TableMaker& operator=(const TableMaker&) = default;
    };
}
