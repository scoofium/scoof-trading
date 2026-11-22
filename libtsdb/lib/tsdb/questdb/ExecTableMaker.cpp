#include "tsdb/questdb/ExecTableMaker.h"

#include <array>
#include <format>
#include <memory>
#include <utility>

#include "connect/https/HttpsConnection.h"
#include "connect/https/error/HttpsError.h"
#include "connect/https/error/HttpsStage.h"
#include "connect/https/message/HttpsRequest.h"
#include "connect/https/message/HttpsResult.h"
#include "tsdb/questdb/CreateTable.h"

namespace scoof::tsdb::questdb {
    namespace {
        // As much of an answer as an error tells: QuestDB's are short JSON.
        constexpr std::size_t MAX_TOLD = 300;

        [[nodiscard]]
        bool unreserved(const char c) noexcept {
            return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~';
        }
    }

    std::string url_encoded(const std::string_view text) {
        constexpr std::array<char, 16> HEX{'0', '1', '2', '3', '4', '5', '6', '7', '8', '9', 'A', 'B', 'C', 'D', 'E', 'F'};
        std::string encoded;
        encoded.reserve(text.size() * 3);
        for (const char c: text) {
            if (unreserved(c)) {
                encoded.push_back(c);
            } else {
                const auto byte = static_cast<unsigned char>(c);
                encoded.push_back('%');
                encoded.push_back(HEX[byte >> 4]);
                encoded.push_back(HEX[byte & 0x0F]);
            }
        }
        return encoded;
    }

    ExecTableMaker::ExecTableMaker(https::HttpsClient client, std::string authorization, const QuestDbOptions options):
        _client(std::move(client)),
        _authorization(std::move(authorization)),
        _options(options) {}

    void ExecTableMaker::make(const TableSchema& table, Done done) {
        https::HttpsRequest request{.target = "/exec?query=" + url_encoded(create_table(table, _options))};
        if (!_authorization.empty()) {
            request.headers.push_back({"Authorization", _authorization});
        }
        // The client is destroyed with the maker, calling nothing back then; its handler is
        // called once, so `done` moves into it.
        _client.request(std::move(request), [done = std::move(done)](const https::HttpsResult& result, https::HttpsConnection) mutable {
            if (result && result->status == 200) {
                return done({});
            }
            if (result) {
                return done(std::unexpected(TableError{.errc = TableErrc::refused,
                                                       .detail = std::format("{} {}", result->status, std::string_view(result->body).substr(0, MAX_TOLD))}));
            }
            const auto& failure = result.error();
            auto detail = std::format("{} ({})", failure.error.message(), failure.cause.message());
            if (failure.error == https::errc::connection_lost && failure.stage == https::HttpsStage::read) {
                // What a server that speaks no HTTP does with a request, as QuestDB's port of ILP
                // over TCP, 9009, which is easily named instead.
                detail += "; is it QuestDB's HTTP port (9000 by default)?";
            }
            done(std::unexpected(TableError{.errc = TableErrc::unreachable, .detail = std::move(detail)}));
        });
    }
}
