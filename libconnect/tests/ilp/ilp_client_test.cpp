// Tests for IlpClient against a local plain HTTP server that answers as QuestDB does: its
// /settings, then its /write, with the statuses and error bodies QuestDB gives.

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <functional>
#include <mutex>
#include <optional>
#include <stop_token>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <boost/asio/io_context.hpp>
#include <boost/asio/ip/tcp.hpp>

#include "connect/https/error/HttpsError.h"
#include "connect/ilp/IlpClient.h"
#include "connect/ilp/error/IlpErrc.h"
#include "connect/io/IOContext.h"
#include "connect/io/Timer.h"
#include "HttpTestServer.h"

namespace {
    using scoof::ilp::IlpBuffer;
    using scoof::ilp::IlpClient;
    using scoof::ilp::IlpEndpoint;
    using scoof::ilp::IlpFailure;
    using scoof::ilp::IlpOptions;
    using scoof::ilp::IlpVersion;
    using scoof::ilp::errc;
    using scoof::io::IOContext;
    using scoof::test::HttpReceived;
    using scoof::test::HttpTestServer;
    using namespace std::chrono_literals;

    constexpr auto SETTINGS_OF_ALL = R"({"config":{"line.proto.support.versions":[1,2,3],"cairo.max.file.name.length":127}})";

    // QuestDB's answers: its settings, and every batch taken.
    HttpTestServer::Reply questdb(const HttpReceived& request) {
        if (request.target == "/settings") {
            return HttpTestServer::Respond{.body = SETTINGS_OF_ALL, .headers = {{"Content-Type", "application/json"}}};
        }
        return HttpTestServer::Respond{.status = 204};
    }

    // Answers the settings as QuestDB does, and each write as `write` says.
    HttpTestServer::Script with_writes(std::function<HttpTestServer::Reply(const HttpReceived&)> write) {
        return [write = std::move(write)](const HttpReceived& request) -> HttpTestServer::Reply {
            if (request.target == "/settings") {
                return questdb(request);
            }
            return write(request);
        };
    }

    std::vector<HttpReceived> writes_of(const HttpTestServer& server) {
        std::vector<HttpReceived> writes;
        for (auto& request: server.received()) {
            if (request.target != "/settings") {
                writes.push_back(std::move(request));
            }
        }
        return writes;
    }

    std::size_t settings_asked(const HttpTestServer& server) {
        std::size_t count = 0;
        for (const auto& request: server.received()) {
            count += request.target == "/settings" ? 1 : 0;
        }
        return count;
    }

    // Runs `context` until it is stopped, or for at most `deadline`.
    void run_with_deadline(const IOContext& context, const std::chrono::milliseconds deadline = 10s) {
        std::jthread watchdog([&context, deadline](const std::stop_token& stop) {
            std::mutex mutex;
            std::condition_variable_any cv;
            std::unique_lock lock(mutex);
            if (!cv.wait_for(lock, stop, deadline, [&stop] { return stop.stop_requested(); })) {
                context.stop();
            }
        });
        context.run();
    }

    IlpBuffer line(const IlpVersion version, const std::string& table, const std::int64_t value) {
        IlpBuffer buffer(version);
        EXPECT_TRUE(buffer.table(table).int64("x", value).at_now());
        return buffer;
    }

    // A client of a context of its own, its failures kept.
    class TestClient final {
    public:
        explicit TestClient(const std::string& port, IlpOptions options = {}, const std::string& host = "localhost") {
            options.on_failure = [this](const IlpFailure& failure) { failures.push_back(failure); };
            auto created = IlpClient::create(context, IlpEndpoint{.host = host, .port = port}, std::move(options));
            if (!created) {
                throw std::system_error(created.error());
            }
            client.emplace(std::move(*created));
        }

        void send(IlpBuffer buffer) const {
            const auto sent = client->send(std::move(buffer));
            EXPECT_TRUE(sent) << sent.error().message();
        }

        // Runs the loop until all that was sent is done with.
        void flush() const {
            client->flush([this] { context.stop(); });
            run_with_deadline(context);
        }

        IOContext context; // first, so that it outlives the client
        std::vector<IlpFailure> failures;
        std::optional<IlpClient> client;
    };

    // A port nothing listens on.
    std::string closed_port() {
        boost::asio::io_context io;
        boost::asio::ip::tcp::acceptor acceptor(io, {boost::asio::ip::address_v4::loopback(), 0});
        return std::to_string(acceptor.local_endpoint().port());
    }
}

TEST(IlpClientTest, AsksForTheSettingsThenWritesTheLines) {
    const HttpTestServer server(questdb);
    const TestClient test(server.port());
    test.send(line(IlpVersion::v3, "a", 1));
    test.send(line(IlpVersion::v3, "b", 2));
    test.flush();

    const auto received = server.received();
    ASSERT_GE(received.size(), 2u);
    EXPECT_EQ(received[0].method, "GET");
    EXPECT_EQ(received[0].target, "/settings");
    const auto writes = writes_of(server);
    ASSERT_FALSE(writes.empty());
    EXPECT_EQ(writes[0].method, "POST");
    EXPECT_EQ(writes[0].target, "/write?precision=n");
    EXPECT_EQ(writes[0].header("Content-Type"), "text/plain; charset=utf-8");
    EXPECT_EQ(writes[0].header("Authorization"), "");
    std::string bodies;
    for (const auto& write: writes) {
        bodies += write.body;
    }
    EXPECT_EQ(bodies, "a x=1i\nb x=2i\n");

    const auto stats = test.client->stats();
    EXPECT_EQ(stats.rows_sent, 2u);
    EXPECT_EQ(stats.bytes_sent, bodies.size());
    EXPECT_EQ(stats.requests_sent, writes.size());
    EXPECT_EQ(stats.rows_failed, 0u);
    EXPECT_EQ(stats.rows_dropped, 0u);
    EXPECT_TRUE(test.failures.empty());
}

TEST(IlpClientTest, BuffersWaitingGoTogetherUpToTheLargestRequest) {
    const HttpTestServer server(questdb);
    // Each buffer is 7 bytes: two fit in a request, not three.
    const TestClient test(server.port(), {.max_request_bytes = 14});
    // Sent before the loop runs, so that all three wait for the settings.
    test.send(line(IlpVersion::v3, "a", 1));
    test.send(line(IlpVersion::v3, "b", 2));
    test.send(line(IlpVersion::v3, "c", 3));
    test.flush();

    const auto writes = writes_of(server);
    ASSERT_EQ(writes.size(), 2u);
    EXPECT_EQ(writes[0].body, "a x=1i\nb x=2i\n");
    EXPECT_EQ(writes[1].body, "c x=3i\n");
    EXPECT_EQ(test.client->stats().requests_sent, 2u);
    EXPECT_EQ(settings_asked(server), 1u);
}

TEST(IlpClientTest, ABufferLargerThanTheLargestRequestGoesAlone) {
    const HttpTestServer server(questdb);
    const TestClient test(server.port(), {.max_request_bytes = 3});
    test.send(line(IlpVersion::v3, "a", 1));
    test.send(line(IlpVersion::v3, "b", 2));
    test.flush();

    const auto writes = writes_of(server);
    ASSERT_EQ(writes.size(), 2u);
    EXPECT_EQ(writes[0].body, "a x=1i\n");
    EXPECT_EQ(writes[1].body, "b x=2i\n");
}

TEST(IlpClientTest, SendsBasicCredentials) {
    const HttpTestServer server(questdb);
    const TestClient test(server.port(), {.username = "user", .password = "pass"});
    test.send(line(IlpVersion::v3, "a", 1));
    test.flush();

    for (const auto& request: server.received()) {
        EXPECT_EQ(request.header("Authorization"), "Basic dXNlcjpwYXNz") << request.target;
    }
}

TEST(IlpClientTest, SendsATokenInsteadOfCredentials) {
    const HttpTestServer server(questdb);
    const TestClient test(server.port(), {.username = "user", .password = "pass", .token = "secret"});
    test.send(line(IlpVersion::v3, "a", 1));
    test.flush();

    for (const auto& request: server.received()) {
        EXPECT_EQ(request.header("Authorization"), "Bearer secret") << request.target;
    }
}

TEST(IlpClientTest, AServerWithoutSettingsTakesTheFirstVersionAlone) {
    const auto old_server = [](const HttpReceived& request) -> HttpTestServer::Reply {
        if (request.target == "/settings") {
            return HttpTestServer::Respond{.status = 404};
        }
        return HttpTestServer::Respond{.status = 204};
    };
    {
        const HttpTestServer server(old_server);
        const TestClient test(server.port(), {.version = IlpVersion::v1});
        test.send(line(IlpVersion::v1, "a", 1));
        test.flush();
        EXPECT_EQ(test.client->stats().rows_sent, 1u);
        EXPECT_TRUE(test.failures.empty());
    }
    {
        const HttpTestServer server(old_server);
        const TestClient test(server.port(), {.version = IlpVersion::v2});
        test.send(line(IlpVersion::v2, "a", 1));
        test.flush();
        ASSERT_EQ(test.failures.size(), 1u);
        EXPECT_EQ(test.failures[0].error, errc::version_unsupported);
        EXPECT_TRUE(writes_of(server).empty());
    }
}

TEST(IlpClientTest, LinesGoWhereTheOptionsSay) {
    const HttpTestServer server(questdb);
    const TestClient test(server.port(), {.write_target = "/api/v2/write?bucket=b&precision=ns"});
    test.send(line(IlpVersion::v3, "a", 1));
    test.flush();

    const auto writes = writes_of(server);
    ASSERT_EQ(writes.size(), 1u);
    EXPECT_EQ(writes[0].target, "/api/v2/write?bucket=b&precision=ns");
    EXPECT_TRUE(test.failures.empty());
}

TEST(IlpClientTest, NoSettingsTargetTakesTheVersionAsGivenWithoutAsking) {
    // A server with no /settings would lose a v3 batch if it were asked (it is taken as of v1
    // alone): not being asked, it takes it.
    const HttpTestServer server([](const HttpReceived& request) -> HttpTestServer::Reply {
        return HttpTestServer::Respond{.status = request.target == "/settings" ? 404u : 204u};
    });
    const TestClient test(server.port(), {.settings_target = ""});
    test.send(line(IlpVersion::v3, "a", 1));
    test.flush();

    EXPECT_EQ(settings_asked(server), 0u);
    const auto writes = writes_of(server);
    ASSERT_EQ(writes.size(), 1u);
    EXPECT_EQ(writes[0].body, "a x=1i\n");
    EXPECT_TRUE(test.failures.empty());
}

TEST(IlpClientTest, ASettingsWithoutVersionsTakesTheFirstVersionAlone) {
    const HttpTestServer server([](const HttpReceived& request) -> HttpTestServer::Reply {
        if (request.target == "/settings") {
            return HttpTestServer::Respond{.body = R"({"config":{}})"};
        }
        return HttpTestServer::Respond{.status = 204};
    });
    const TestClient test(server.port());
    test.send(line(IlpVersion::v3, "a", 1));
    test.flush();
    ASSERT_EQ(test.failures.size(), 1u);
    EXPECT_EQ(test.failures[0].error, errc::version_unsupported);
}

TEST(IlpClientTest, EveryBatchIsLostWhenTheServerDoesNotTakeTheVersion) {
    const HttpTestServer server([](const HttpReceived& request) -> HttpTestServer::Reply {
        if (request.target == "/settings") {
            return HttpTestServer::Respond{.body = R"({"config":{"line.proto.support.versions":[1,2]}})"};
        }
        return HttpTestServer::Respond{.status = 204};
    });
    const TestClient test(server.port(), {.max_request_bytes = 1});
    test.send(line(IlpVersion::v3, "a", 1));
    test.send(line(IlpVersion::v3, "b", 2));
    test.flush();

    ASSERT_EQ(test.failures.size(), 2u);
    for (const auto& failure: test.failures) {
        EXPECT_EQ(failure.error, errc::version_unsupported);
        EXPECT_EQ(failure.rows, 1u);
    }
    EXPECT_EQ(test.client->stats().rows_failed, 2u);
    EXPECT_EQ(settings_asked(server), 1u);
    EXPECT_TRUE(writes_of(server).empty());
}

TEST(IlpClientTest, RefusedLinesAreLostWithWhatTheServerSaid) {
    const HttpTestServer server(with_writes([](const HttpReceived&) -> HttpTestServer::Reply {
        return HttpTestServer::Respond{
            .status = 400,
            .body = R"({"code":"invalid","message":"cast error for line protocol float","line":2,"errorId":"9b1c-3"})",
            .headers = {{"Content-Type", "application/json; charset=utf-8"}},
        };
    }));
    const TestClient test(server.port());
    IlpBuffer buffer(IlpVersion::v3);
    ASSERT_TRUE(buffer.table("a").int64("x", 1).at_now());
    ASSERT_TRUE(buffer.table("a").string("x", "text").at_now());
    test.send(std::move(buffer));
    test.flush();

    ASSERT_EQ(test.failures.size(), 1u);
    const auto& failure = test.failures[0];
    EXPECT_EQ(failure.error, errc::rejected);
    EXPECT_EQ(failure.status, 400u);
    EXPECT_EQ(failure.message, "cast error for line protocol float");
    EXPECT_EQ(failure.code, "invalid");
    EXPECT_EQ(failure.error_id, "9b1c-3");
    EXPECT_EQ(failure.line, 2);
    EXPECT_EQ(failure.rows, 2u);
    // Refused data would be refused again: it is not sent twice.
    EXPECT_EQ(writes_of(server).size(), 1u);
    EXPECT_EQ(test.client->stats().rows_failed, 2u);
    EXPECT_EQ(test.client->stats().retries, 0u);
}

TEST(IlpClientTest, AnErrorThatIsNotJsonIsGivenAsItIs) {
    const HttpTestServer server(with_writes([](const HttpReceived&) -> HttpTestServer::Reply {
        return HttpTestServer::Respond{.status = 413, .body = "too large"};
    }));
    const TestClient test(server.port());
    test.send(line(IlpVersion::v3, "a", 1));
    test.flush();

    ASSERT_EQ(test.failures.size(), 1u);
    EXPECT_EQ(test.failures[0].error, errc::rejected);
    EXPECT_EQ(test.failures[0].message, "too large");
    EXPECT_EQ(test.failures[0].line, std::nullopt);
}

TEST(IlpClientTest, ALongErrorIsCutShort) {
    // As a proxy's page of HTML would be: told, but not whole.
    const HttpTestServer server(with_writes([](const HttpReceived&) -> HttpTestServer::Reply {
        return HttpTestServer::Respond{.status = 502, .body = std::string(64 * 1024, 'x')};
    }));
    const TestClient test(server.port(), {.retry_timeout = 0ms});
    test.send(line(IlpVersion::v3, "a", 1));
    test.flush();

    ASSERT_EQ(test.failures.size(), 1u);
    EXPECT_LE(test.failures[0].message.size(), 1024u + 3u);
    EXPECT_TRUE(test.failures[0].message.starts_with("xxxx"));
    EXPECT_TRUE(test.failures[0].message.ends_with("\xE2\x80\xA6")) << test.failures[0].message.size(); // an ellipsis, in UTF-8
}

TEST(IlpClientTest, AServerWithoutIlpLosesTheBatch) {
    const HttpTestServer server(with_writes([](const HttpReceived&) -> HttpTestServer::Reply {
        return HttpTestServer::Respond{.status = 404};
    }));
    const TestClient test(server.port());
    test.send(line(IlpVersion::v3, "a", 1));
    test.flush();

    ASSERT_EQ(test.failures.size(), 1u);
    EXPECT_EQ(test.failures[0].error, errc::not_ilp);
}

TEST(IlpClientTest, RefusedCredentialsAreNotTriedAgain) {
    const HttpTestServer server([](const HttpReceived&) -> HttpTestServer::Reply {
        return HttpTestServer::Respond{.status = 401, .body = "Unauthorized"};
    });
    const TestClient test(server.port(), {.username = "user", .password = "wrong"});
    test.send(line(IlpVersion::v3, "a", 1));
    test.flush();

    ASSERT_EQ(test.failures.size(), 1u);
    EXPECT_EQ(test.failures[0].error, errc::unauthorized);
    EXPECT_EQ(test.failures[0].status, 401u);
    EXPECT_EQ(server.received().size(), 1u);
}

TEST(IlpClientTest, ABusyServerIsAskedAgainUntilItTakesTheBatch) {
    std::atomic<int> writes{0};
    const HttpTestServer server(with_writes([&writes](const HttpReceived&) -> HttpTestServer::Reply {
        return HttpTestServer::Respond{.status = ++writes <= 2 ? 503u : 204u};
    }));
    const TestClient test(server.port());
    test.send(line(IlpVersion::v3, "a", 1));
    test.flush();

    EXPECT_TRUE(test.failures.empty());
    const auto stats = test.client->stats();
    EXPECT_EQ(stats.rows_sent, 1u);
    EXPECT_EQ(stats.retries, 2u);
    const auto received = writes_of(server);
    ASSERT_EQ(received.size(), 3u);
    for (const auto& request: received) {
        EXPECT_EQ(request.body, "a x=1i\n");
    }
}

TEST(IlpClientTest, AServerErrorNotOfTheBusyIsNotTriedAgain) {
    const HttpTestServer server(with_writes([](const HttpReceived&) -> HttpTestServer::Reply {
        return HttpTestServer::Respond{.status = 501};
    }));
    const TestClient test(server.port());
    test.send(line(IlpVersion::v3, "a", 1));
    test.flush();

    ASSERT_EQ(test.failures.size(), 1u);
    EXPECT_EQ(test.failures[0].error, errc::server_error);
    EXPECT_EQ(writes_of(server).size(), 1u);
}

TEST(IlpClientTest, RetriesStopAtTheRetryTimeout) {
    const HttpTestServer server(with_writes([](const HttpReceived&) -> HttpTestServer::Reply {
        return HttpTestServer::Respond{.status = 503};
    }));
    const TestClient test(server.port(), {.retry_timeout = 200ms, .first_backoff = 10ms, .max_backoff = 40ms});
    const auto start = std::chrono::steady_clock::now();
    test.send(line(IlpVersion::v3, "a", 1));
    test.flush();
    const auto took = std::chrono::steady_clock::now() - start;

    ASSERT_EQ(test.failures.size(), 1u);
    EXPECT_EQ(test.failures[0].error, errc::server_error);
    EXPECT_EQ(test.failures[0].status, 503u);
    EXPECT_GE(test.client->stats().retries, 3u);
    EXPECT_EQ(writes_of(server).size(), test.client->stats().retries + 1);
    EXPECT_GE(took, 150ms);
    EXPECT_LT(took, 5s);
}

TEST(IlpClientTest, NoRetryTimeoutSendsOnce) {
    const HttpTestServer server(with_writes([](const HttpReceived&) -> HttpTestServer::Reply {
        return HttpTestServer::Respond{.status = 503};
    }));
    const TestClient test(server.port(), {.retry_timeout = 0ms});
    test.send(line(IlpVersion::v3, "a", 1));
    test.flush();

    ASSERT_EQ(test.failures.size(), 1u);
    EXPECT_EQ(writes_of(server).size(), 1u);
}

TEST(IlpClientTest, AConnectionLostIsTriedAgain) {
    std::atomic<int> writes{0};
    const HttpTestServer server(with_writes([&writes](const HttpReceived&) -> HttpTestServer::Reply {
        if (++writes == 1) {
            return HttpTestServer::Drop{};
        }
        return HttpTestServer::Respond{.status = 204};
    }));
    const TestClient test(server.port());
    test.send(line(IlpVersion::v3, "a", 1));
    test.flush();

    EXPECT_TRUE(test.failures.empty());
    EXPECT_EQ(test.client->stats().rows_sent, 1u);
    EXPECT_EQ(writes_of(server).size(), 2u);
}

TEST(IlpClientTest, AServerNotThereIsTriedUntilTheRetryTimeout) {
    // One address, not localhost's two, and a timeout longer than a refused attempt: Windows
    // takes ~2s to refuse one, which with a shorter timeout would leave no time to try again.
    const TestClient test(closed_port(), {.retry_timeout = 3s, .first_backoff = 10ms, .max_backoff = 500ms}, "127.0.0.1");
    test.send(line(IlpVersion::v3, "a", 1));
    test.flush();

    ASSERT_EQ(test.failures.size(), 1u);
    EXPECT_EQ(test.failures[0].error, errc::unreachable);
    EXPECT_EQ(test.failures[0].cause, scoof::https::errc::connect_failed);
    EXPECT_EQ(test.failures[0].status, 0u);
    EXPECT_GT(test.client->stats().retries, 0u);
}

TEST(IlpClientTest, TheSettingsAreAskedForAgainAfterTheyFailed) {
    std::atomic<int> asked{0};
    const HttpTestServer server([&asked](const HttpReceived& request) -> HttpTestServer::Reply {
        if (request.target == "/settings" && ++asked == 1) {
            return HttpTestServer::Respond{.status = 503};
        }
        return questdb(request);
    });
    const TestClient test(server.port());
    test.send(line(IlpVersion::v3, "a", 1));
    test.flush();

    EXPECT_TRUE(test.failures.empty());
    EXPECT_EQ(settings_asked(server), 2u);
    EXPECT_EQ(test.client->stats().rows_sent, 1u);
}

TEST(IlpClientTest, UnreadableSettingsLoseTheBatch) {
    const HttpTestServer server([](const HttpReceived& request) -> HttpTestServer::Reply {
        if (request.target == "/settings") {
            return HttpTestServer::Respond{.body = "<html>"};
        }
        return HttpTestServer::Respond{.status = 204};
    });
    const TestClient test(server.port());
    test.send(line(IlpVersion::v3, "a", 1));
    test.flush();

    ASSERT_EQ(test.failures.size(), 1u);
    EXPECT_EQ(test.failures[0].error, errc::protocol_error);
}

TEST(IlpClientTest, SendIsRefusedOnceTooMuchWaits) {
    const HttpTestServer server(with_writes([](const HttpReceived&) -> HttpTestServer::Reply { return HttpTestServer::Hang{}; }));
    const TestClient test(server.port(), {.max_pending_bytes = 10});
    test.send(line(IlpVersion::v3, "a", 1)); // 7 bytes: below the limit when sent
    test.send(line(IlpVersion::v3, "b", 2)); // 14: past it after
    const auto refused = test.client->send(line(IlpVersion::v3, "c", 3));
    ASSERT_FALSE(refused);
    EXPECT_EQ(refused.error(), errc::queue_full);
    EXPECT_EQ(test.client->stats().rows_dropped, 1u);

    // Closing drops what waits and the batch hanging, counting them, and ends the flush.
    bool flushed = false;
    test.client->flush([&] { flushed = true; });
    const auto close = test.context.after(200ms, [&] {
        test.client->close();
        test.context.post([&] { test.context.stop(); });
    });
    run_with_deadline(test.context);

    EXPECT_TRUE(flushed);
    const auto stats = test.client->stats();
    EXPECT_EQ(stats.rows_dropped, 3u);
    EXPECT_EQ(stats.rows_sent, 0u);
    EXPECT_EQ(stats.rows_failed, 0u);
    EXPECT_TRUE(test.failures.empty());
}

TEST(IlpClientTest, BuffersOfAnotherVersionAreRefused) {
    const TestClient test(closed_port());
    const auto refused = test.client->send(line(IlpVersion::v2, "a", 1));
    ASSERT_FALSE(refused);
    EXPECT_EQ(refused.error(), errc::wrong_version);
    EXPECT_EQ(test.client->buffer().version(), IlpVersion::v3);
}

TEST(IlpClientTest, NothingIsTakenOnceClosed) {
    const TestClient test(closed_port());
    test.client->close();
    const auto refused = test.client->send(line(IlpVersion::v3, "a", 1));
    ASSERT_FALSE(refused);
    EXPECT_EQ(refused.error(), errc::closed);
}

TEST(IlpClientTest, AnEmptyBufferIsTakenAndNothingSent) {
    const HttpTestServer server(questdb);
    const TestClient test(server.port());
    test.send(test.client->buffer());
    test.flush();
    EXPECT_TRUE(server.received().empty());
}

TEST(IlpClientTest, ALineBegunIsNotSent) {
    const HttpTestServer server(questdb);
    const TestClient test(server.port());
    IlpBuffer buffer = line(IlpVersion::v3, "a", 1);
    buffer.table("b").int64("x", 2);
    test.send(std::move(buffer));
    test.flush();

    const auto writes = writes_of(server);
    ASSERT_EQ(writes.size(), 1u);
    EXPECT_EQ(writes[0].body, "a x=1i\n");
}

TEST(IlpClientTest, AFlushWithNothingSentIsCalledAtOnce) {
    const TestClient test(closed_port());
    test.flush(); // stops the loop, or the deadline does and the test takes 10s
    EXPECT_TRUE(test.failures.empty());
}

TEST(IlpClientTest, BuffersSentFromAnotherThreadAllGo) {
    const HttpTestServer server(questdb);
    const TestClient test(server.port());
    constexpr int COUNT = 200;
    std::jthread sender([&] {
        for (int i = 0; i < COUNT; ++i) {
            test.send(line(IlpVersion::v3, "a", i));
        }
        test.client->flush([&] { test.context.stop(); });
    });
    run_with_deadline(test.context);
    sender.join();

    std::string bodies;
    for (const auto& write: writes_of(server)) {
        bodies += write.body;
    }
    std::string expected;
    for (int i = 0; i < COUNT; ++i) {
        expected += "a x=" + std::to_string(i) + "i\n";
    }
    EXPECT_EQ(bodies, expected);
    EXPECT_EQ(test.client->stats().rows_sent, static_cast<std::size_t>(COUNT));
}

TEST(IlpClientTest, DestroyingTheClientWithABatchOnItsWayCallsNothingBack) {
    const HttpTestServer server(with_writes([](const HttpReceived&) -> HttpTestServer::Reply { return HttpTestServer::Hang{}; }));
    TestClient test(server.port());
    bool flushed = false;
    test.send(line(IlpVersion::v3, "a", 1));
    test.client->flush([&] { flushed = true; });
    const auto destroy = test.context.after(200ms, [&] { test.client.reset(); });
    const auto stop = test.context.after(400ms, [&] { test.context.stop(); });
    run_with_deadline(test.context);

    EXPECT_FALSE(test.client);
    EXPECT_FALSE(flushed);
    EXPECT_TRUE(test.failures.empty());
}

TEST(IlpClientTest, AFlushCalledBackAsTheClientClosesMayDestroyIt) {
    // The batch on its way is aborted by close(), which calls the flushes waiting for it: the
    // first destroys the client, and the second, as everything else, is called back no more.
    const HttpTestServer server(with_writes([](const HttpReceived&) -> HttpTestServer::Reply { return HttpTestServer::Hang{}; }));
    TestClient test(server.port());
    bool second = false;
    test.send(line(IlpVersion::v3, "a", 1));
    test.client->flush([&] { test.client.reset(); });
    test.client->flush([&] { second = true; });
    const auto close = test.context.after(200ms, [&] { test.client->close(); });
    const auto stop = test.context.after(400ms, [&] { test.context.stop(); });
    run_with_deadline(test.context);

    EXPECT_FALSE(test.client);
    EXPECT_FALSE(second);
}

TEST(IlpClientTest, AFailureHandlerMayCloseTheClient) {
    const HttpTestServer server(with_writes([](const HttpReceived&) -> HttpTestServer::Reply {
        return HttpTestServer::Respond{.status = 400};
    }));
    TestClient test(server.port(), {.max_request_bytes = 1});
    // Its own handler, which closes the client at the first failure.
    std::optional<IlpClient> client;
    int failures = 0;
    auto created = IlpClient::create(test.context, {.host = "localhost", .port = server.port()},
                                     {.max_request_bytes = 1, .on_failure = [&](const IlpFailure&) {
                                          ++failures;
                                          client->close();
                                      }});
    ASSERT_TRUE(created);
    client.emplace(std::move(*created));
    ASSERT_TRUE(client->send(line(IlpVersion::v3, "a", 1)));
    ASSERT_TRUE(client->send(line(IlpVersion::v3, "b", 2)));
    client->flush([&] { test.context.stop(); });
    run_with_deadline(test.context);

    EXPECT_EQ(failures, 1);
    EXPECT_EQ(client->stats().rows_failed, 1u);
    EXPECT_EQ(client->stats().rows_dropped, 1u);
}
