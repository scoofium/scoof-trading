#include "tsdb/questdb/QuestDb.h"

#include <utility>

#include "connect/https/HttpsClient.h"
#include "connect/ilp/IlpAuthorization.h"
#include "tsdb/questdb/ExecTableMaker.h"

namespace scoof::tsdb::questdb {
    namespace {
        // Where QuestDB takes lines, their designated timestamps in nanoseconds, as IlpBuffer
        // writes them; and where it says which versions it takes.
        constexpr auto WRITE_TARGET = "/write?precision=n";
        constexpr auto SETTINGS_TARGET = "/settings";
    }

    ilp::IlpOptions QuestDb::ilp_options(ilp::IlpOptions given) const {
        given.write_target = WRITE_TARGET;
        given.settings_target = SETTINGS_TARGET;
        return given;
    }

    std::expected<std::unique_ptr<TableMaker>, std::error_code> QuestDb::table_maker(const io::IOContext& home, const ilp::IlpEndpoint& endpoint,
                                                                                     const ilp::IlpOptions& options) const {
        return https::HttpsClient::create(home, {.host = endpoint.host, .port = endpoint.port},
                                          {.tls = options.tls, .connect_timeout = options.connect_timeout, .request_timeout = options.request_timeout,
                                           .ca_certificates = options.ca_certificates})
            .transform([&](https::HttpsClient&& client) -> std::unique_ptr<TableMaker> {
                return std::make_unique<ExecTableMaker>(std::move(client), ilp::ilp_authorization(options), _options);
            });
    }
}
