#pragma once

#include <string>
#include <string_view>

#include "connect/https/HttpsClient.h"
#include "tsdb/backend/TableMaker.h"
#include "tsdb/questdb/QuestDbOptions.h"

namespace scoof::tsdb::questdb {
    // Makes QuestDB's tables through its /exec, each the CREATE TABLE IF NOT EXISTS of
    // create_table(): taken when QuestDB answers 200, refused with what it said otherwise.
    //
    // On the client's context's thread, the home loop's, whose handlers it calls `done` from.
    class ExecTableMaker final: public TableMaker {
    public:
        // `authorization` is the Authorization header's value, sent when not empty.
        ExecTableMaker(https::HttpsClient client, std::string authorization, QuestDbOptions options);

        void make(const TableSchema& table, Done done) override;

    private:
        https::HttpsClient _client;
        std::string _authorization;
        QuestDbOptions _options;
    };

    // `text` as a URL's query writes it: all but letters, digits and "-_.~" as %XX.
    [[nodiscard]]
    std::string url_encoded(std::string_view text);
}
