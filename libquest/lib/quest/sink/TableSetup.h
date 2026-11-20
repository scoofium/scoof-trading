#pragma once

#include <chrono>
#include <cstddef>
#include <functional>
#include <string>
#include <vector>

#include "connect/https/HttpsClient.h"
#include "connect/https/message/HttpsResult.h"
#include "connect/io/IOContext.h"
#include "connect/io/Timer.h"
#include "output/report/Reporter.h"

namespace scoof::quest {
    // Makes QuestDB's tables, through its /exec, a statement at a time, each CREATE TABLE IF NOT
    // EXISTS: a table already there is kept as it is. Once all are made, `on_ready` is called,
    // once. A statement refused, or a server not there, is told to the reporter, once, and all
    // are tried again after `retry`, until they are made or the setup is destroyed.
    //
    // On the context's thread: its client's, whose handlers it is called back from. `reporter`
    // must outlive it.
    class TableSetup final {
    public:
        TableSetup(const io::IOContext& context, https::HttpsClient client, std::string authorization, std::vector<std::string> statements, output::Reporter& reporter,
                   std::chrono::milliseconds retry, std::move_only_function<void()> on_ready);

        TableSetup(const TableSetup&) = delete;
        TableSetup& operator=(const TableSetup&) = delete;
        TableSetup(TableSetup&&) = delete;
        TableSetup& operator=(TableSetup&&) = delete;

        [[nodiscard]]
        bool done() const noexcept {
            return _next == _statements.size();
        }

    private:
        void send();
        void on_answer(const https::HttpsResult& result);

        const io::IOContext& _context;
        https::HttpsClient _client;
        std::string _authorization;
        std::vector<std::string> _statements;
        output::Reporter& _reporter;
        std::chrono::milliseconds _retry;
        std::move_only_function<void()> _on_ready;
        std::size_t _next{0};
        bool _told{false};
        io::Timer _timer;
    };

    // `text` as a URL's query writes it: all but letters, digits and "-_.~" as %XX.
    [[nodiscard]]
    std::string url_encoded(std::string_view text);
}
