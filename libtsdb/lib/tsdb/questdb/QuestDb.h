#pragma once

#include <expected>
#include <memory>
#include <system_error>

#include "tsdb/backend/TsdbBackend.h"
#include "tsdb/questdb/QuestDbOptions.h"

namespace scoof::tsdb::questdb {
    // QuestDB as a TsdbSink's database: lines to its /write, after its /settings says which
    // versions it takes, at the version the program asks for (v3, its exact decimals, by
    // default), and the tables made through its /exec (ExecTableMaker), over the same HTTP port,
    // with the same credentials.
    //
    // Of any thread: it holds its options alone.
    class QuestDb final: public TsdbBackend {
    public:
        explicit QuestDb(QuestDbOptions options = {}) noexcept:
            _options(options) {}

        [[nodiscard]]
        ilp::IlpOptions ilp_options(ilp::IlpOptions given) const override;

        [[nodiscard]]
        std::expected<std::unique_ptr<TableMaker>, std::error_code> table_maker(const io::IOContext& home, const ilp::IlpEndpoint& endpoint,
                                                                                const ilp::IlpOptions& options) const override;

        [[nodiscard]]
        const QuestDbOptions& options() const noexcept {
            return _options;
        }

    private:
        QuestDbOptions _options;
    };
}
