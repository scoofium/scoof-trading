#pragma once

// QuestDB as tests of what writes to it need it: its /settings, its /exec, which takes every
// statement unless refusing, and its /write, which takes every batch unless refusing; on the
// loopback addresses, over plain HTTP, through connect_test_support's HttpTestServer.

#include <atomic>
#include <cstddef>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

#include "HttpTestServer.h"

namespace scoof::tsdb::test {
    class QuestDbTestServer final {
    public:
        QuestDbTestServer():
            _server([this](const scoof::test::HttpReceived& request) -> scoof::test::HttpTestServer::Reply {
                using Respond = scoof::test::HttpTestServer::Respond;
                if (request.target == "/settings") {
                    return Respond{.body = R"({"config":{"line.proto.support.versions":[1,2,3]}})"};
                }
                if (request.target.starts_with("/exec")) {
                    if (refusing_exec.load()) {
                        return Respond{.status = 400, .body = R"({"error":"no"})"};
                    }
                    return Respond{.body = R"({"ddl":"OK"})"};
                }
                if (refusing.load()) {
                    return Respond{.status = 400, .body = R"({"message":"bad line","line":1})", .headers = {{"Content-Type", "application/json"}}};
                }
                const std::scoped_lock lock(_mutex);
                _taken += request.body;
                return Respond{.status = 204};
            }) {}

        [[nodiscard]]
        std::string port() const {
            return _server.port();
        }

        [[nodiscard]]
        std::vector<scoof::test::HttpReceived> received() const {
            return _server.received();
        }

        // The lines taken so far, every body of /write answered 204, one after the other.
        [[nodiscard]]
        std::string lines() const {
            const std::scoped_lock lock(_mutex);
            return _taken;
        }

        // The statements /exec was sent, as their URLs have them.
        [[nodiscard]]
        std::vector<std::string> statements() const {
            constexpr std::string_view EXEC = "/exec?query=";
            std::vector<std::string> made;
            for (const auto& request: _server.received()) {
                if (request.target.starts_with(EXEC)) {
                    made.push_back(request.target.substr(EXEC.size()));
                }
            }
            return made;
        }

        // How many times `text` holds `part`.
        [[nodiscard]]
        static std::size_t count_of(const std::string_view text, const std::string_view part) {
            std::size_t count = 0;
            for (auto at = text.find(part); at != std::string_view::npos; at = text.find(part, at + part.size())) {
                ++count;
            }
            return count;
        }

        std::atomic<bool> refusing{false};
        std::atomic<bool> refusing_exec{false};

    private:
        mutable std::mutex _mutex;
        std::string _taken;
        scoof::test::HttpTestServer _server; // last: its thread answers through the flags above
    };
}
