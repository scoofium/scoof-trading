#pragma once

#include <expected>
#include <memory>
#include <system_error>

#include "connect/ilp/IlpEndpoint.h"
#include "connect/ilp/IlpOptions.h"
#include "connect/io/IOContext.h"
#include "tsdb/backend/TableMaker.h"

namespace scoof::tsdb {
    // What a TsdbSink needs of a database beyond the lines it writes: where and how the ILP client
    // sends them, and what makes the tables before they go. Each database is a backend of its own,
    // a target of its own, so that a program links only the database it writes to and the rest of
    // libtsdb knows none: QuestDB's is tsdb_questdb (questdb/QuestDb.h).
    //
    // Of any thread: its methods are const, and the sink asks them only as it is made.
    class TsdbBackend {
    public:
        virtual ~TsdbBackend() = default;

        // The options the ILP client is made with: the program's own, its credentials, TLS and
        // timeouts, `given`, with the database's where it says (where it takes lines, whether it
        // says which versions it takes).
        [[nodiscard]]
        virtual ilp::IlpOptions ilp_options(ilp::IlpOptions given) const = 0;

        // What makes the tables, on `home`, of the server at `endpoint`, as `options` (those
        // ilp_options() gave) say to reach it; an error when it cannot be made, as of TLS that
        // cannot be set up.
        [[nodiscard]]
        virtual std::expected<std::unique_ptr<TableMaker>, std::error_code> table_maker(const io::IOContext& home, const ilp::IlpEndpoint& endpoint,
                                                                                        const ilp::IlpOptions& options) const = 0;

    protected:
        TsdbBackend() = default;
        TsdbBackend(const TsdbBackend&) = default;
        TsdbBackend& operator=(const TsdbBackend&) = default;
    };
}
