// Tests for RedisClient against a local Redis-speaking server, so they need neither Redis nor
// internet access.

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <boost/asio/io_context.hpp>
#include <boost/asio/ip/tcp.hpp>

#include "RedisTestServer.h"
#include "connect/io/IOContext.h"
#include "connect/redis/RedisClient.h"
#include "connect/redis/error/RedisError.h"
#include "tls_test_utils.h"

namespace {
    using scoof::io::IOContext;
    using scoof::redis::RedisClient;
    using scoof::redis::RedisEndpoint;
    using scoof::redis::RedisFailure;
    using scoof::redis::RedisMessage;
    using scoof::redis::RedisOptions;
    using scoof::redis::RedisRequest;
    using scoof::redis::RedisResult;
    using scoof::redis::RedisType;
    using scoof::redis::errc;
    using scoof::test::RedisTestServer;
    using scoof::test::make_localhost_certificate;
    using namespace std::chrono_literals;

    using Command = RedisTestServer::Command;
    using Answer = RedisTestServer::Answer;

    // Polls `context` until `done`, or for at most `deadline`; whether `done` came.
    bool run_until(const IOContext& context, const std::function<bool()>& done, const std::chrono::milliseconds deadline = 10s) {
        const auto end = std::chrono::steady_clock::now() + deadline;
        while (!done()) {
            if (std::chrono::steady_clock::now() > end) {
                return false;
            }
            if (context.poll() == 0) {
                std::this_thread::sleep_for(1ms);
            }
        }
        return true;
    }

    // Polls `context` for `duration`.
    void run_for(const IOContext& context, const std::chrono::milliseconds duration) {
        const bool never = run_until(context, [] { return false; }, duration);
        EXPECT_FALSE(never);
    }

    RedisClient make_client(const IOContext& context, RedisEndpoint endpoint, RedisOptions options = {}) {
        auto client = RedisClient::create(context, std::move(endpoint), std::move(options));
        if (!client) {
            throw std::system_error(client.error());
        }
        return std::move(*client);
    }

    RedisClient make_client(const IOContext& context, const RedisTestServer& server, RedisOptions options = {}) {
        return make_client(context, RedisEndpoint{.host = "localhost", .port = server.port()}, std::move(options));
    }

    // Sends `request` and runs the loop until its handler is called.
    RedisResult execute(const IOContext& context, const RedisClient& client, RedisRequest request) {
        std::optional<RedisResult> result;
        client.execute(std::move(request), [&result](RedisResult r) { result = std::move(r); });
        if (!run_until(context, [&result] { return result.has_value(); })) {
            throw std::runtime_error("the request's handler was not called");
        }
        return std::move(*result);
    }

    // Runs the loop until the server has received `count` commands of that name.
    bool wait_for_commands(const IOContext& context, const RedisTestServer& server, const std::string& name, const std::size_t count = 1) {
        return run_until(context, [&] { return server.commands(name).size() >= count; });
    }

    // A message as kept by a test, as RedisMessage views what lives only during the call.
    struct Received final {
        std::string channel;
        std::string payload;
        std::string pattern;
    };

    // A port on 127.0.0.1 that nothing listens on.
    std::string closed_port() {
        boost::asio::io_context io;
        boost::asio::ip::tcp::acceptor acceptor(io, {boost::asio::ip::address_v4::loopback(), 0});
        return std::to_string(acceptor.local_endpoint().port());
    }

    [[nodiscard]]
    std::optional<Answer> hang_on(const Command& command, const std::string& name) {
        if (command.args.front() == name) {
            return RedisTestServer::Hang{};
        }
        return std::nullopt;
    }
}

TEST(RedisLocalTest, PipelineGetsAReplyPerCommandInOrder) {
    const RedisTestServer server;
    const IOContext context;
    const auto client = make_client(context, server);

    RedisRequest request("SET", "price", 101.5);
    request.push("GET", "price").push("INCR", "count").push("PING");
    const auto result = execute(context, client, std::move(request));

    ASSERT_TRUE(result) << result.error().error.message();
    ASSERT_EQ(result->size(), 4u);
    EXPECT_EQ((*result)[0].text().value(), "OK");
    EXPECT_DOUBLE_EQ((*result)[1].real().value(), 101.5);
    EXPECT_EQ((*result)[2].integer().value(), 1);
    EXPECT_EQ((*result)[3].text().value(), "PONG");

    const auto sets = server.commands("SET");
    ASSERT_EQ(sets.size(), 1u);
    EXPECT_EQ(sets.front().args, (std::vector<std::string>{"SET", "price", "101.5"}));
}

TEST(RedisLocalTest, ConnectsWithHelloNamingTheClient) {
    const RedisTestServer server;
    const IOContext context;
    const auto client = make_client(context, server);

    ASSERT_TRUE(execute(context, client, RedisRequest("PING")));
    const auto commands = server.commands();
    ASSERT_FALSE(commands.empty());
    EXPECT_EQ(commands.front().args, (std::vector<std::string>{"HELLO", "3", "SETNAME", "scoof"}));
    EXPECT_TRUE(server.commands("SELECT").empty());
}

TEST(RedisLocalTest, CredentialsAndDatabaseAreSentOnEveryConnection) {
    RedisTestServer server;
    const IOContext context;
    const auto client = make_client(context, server, {.username = "trader", .password = "secret", .database = 2, .client_name = "", .reconnect_wait = 20ms});

    ASSERT_TRUE(execute(context, client, RedisRequest("PING")));
    server.drop();
    ASSERT_TRUE(wait_for_commands(context, server, "HELLO", 2));
    ASSERT_TRUE(execute(context, client, RedisRequest("PING")));

    for (const auto& hello: server.commands("HELLO")) {
        EXPECT_EQ(hello.args, (std::vector<std::string>{"HELLO", "3", "AUTH", "trader", "secret"}));
    }
    const auto selects = server.commands("SELECT");
    ASSERT_EQ(selects.size(), 2u);
    EXPECT_EQ(selects.back().args, (std::vector<std::string>{"SELECT", "2"}));
    EXPECT_EQ(selects.back().connection, 1u);
}

TEST(RedisLocalTest, ErrorReplyFailsOnlyItsCommand) {
    const RedisTestServer server([](const Command& command) -> std::optional<Answer> {
        if (command.args.front() == "FAIL") {
            return RedisTestServer::Send{"-ERR no such thing\r\n"};
        }
        return std::nullopt;
    });
    const IOContext context;
    const auto client = make_client(context, server);

    RedisRequest request("SET", "a", "1");
    request.push("FAIL").push("GET", "a").push("GET", "missing");
    const auto result = execute(context, client, std::move(request));

    ASSERT_TRUE(result);
    ASSERT_EQ(result->size(), 4u);
    EXPECT_TRUE((*result)[1].is_error());
    const auto failure = (*result)[1].text().error();
    EXPECT_EQ(failure.error, errc::server_error);
    EXPECT_EQ(failure.detail, "ERR no such thing");
    EXPECT_EQ((*result)[2].integer().value(), 1);
    EXPECT_EQ((*result)[3].text().error().error, errc::null_reply);
}

TEST(RedisLocalTest, AggregateRepliesKeepTheirShape) {
    const RedisTestServer server([](const Command& command) -> std::optional<Answer> {
        if (command.args.front() == "HGETALL") {
            return RedisTestServer::Send{"%2\r\n" + RedisTestServer::bulk("bid") + RedisTestServer::bulk("100") +
                                         RedisTestServer::bulk("ask") + RedisTestServer::bulk("101")};
        }
        if (command.args.front() == "NESTED") {
            return RedisTestServer::Send{RedisTestServer::array({RedisTestServer::array({":5\r\n", ",0.25\r\n"}), "_\r\n", "#t\r\n"})};
        }
        return std::nullopt;
    });
    const IOContext context;
    const auto client = make_client(context, server);

    RedisRequest request("HGETALL", "book");
    request.push("NESTED");
    const auto result = execute(context, client, std::move(request));

    ASSERT_TRUE(result);
    ASSERT_EQ(result->size(), 2u);
    const auto& book = (*result)[0];
    EXPECT_EQ(book.type(), RedisType::map);
    const auto fields = book.elements();
    ASSERT_EQ(fields.size(), 4u);
    EXPECT_EQ(fields[2].text().value(), "ask");
    EXPECT_EQ(fields[3].integer().value(), 101);

    const auto nested = (*result)[1].elements();
    ASSERT_EQ(nested.size(), 3u);
    const auto inner = nested[0].elements();
    ASSERT_EQ(inner.size(), 2u);
    EXPECT_EQ(inner[0].integer().value(), 5);
    EXPECT_DOUBLE_EQ(inner[1].real().value(), 0.25);
    EXPECT_TRUE(nested[1].is_null());
    EXPECT_TRUE(nested[2].boolean().value());
}

TEST(RedisLocalTest, EmptyRequestCompletesWithNoReplies) {
    const RedisTestServer server;
    const IOContext context;
    const auto client = make_client(context, server);

    const auto result = execute(context, client, RedisRequest{});
    ASSERT_TRUE(result);
    EXPECT_TRUE(result->empty());
}

TEST(RedisLocalTest, RequestTimesOutWhenTheServerDoesNotAnswer) {
    const RedisTestServer server([](const Command& command) { return hang_on(command, "SLOW"); });
    const IOContext context;
    const auto client = make_client(context, server, {.request_timeout = 200ms});

    const auto start = std::chrono::steady_clock::now();
    const auto result = execute(context, client, RedisRequest("SLOW"));
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error().error, errc::timeout);
    EXPECT_LT(std::chrono::steady_clock::now() - start, 5s);
}

TEST(RedisLocalTest, RequestWaitsForAMissingServerUntilItTimesOut) {
    const IOContext context;
    std::vector<std::string> log;
    const auto client = make_client(context, RedisEndpoint{.host = "127.0.0.1", .port = closed_port()}, {
        .request_timeout = 300ms,
        .reconnect_wait = 50ms,
        .log = [&log](const std::string_view line) { log.emplace_back(line); },
    });

    const auto result = execute(context, client, RedisRequest("PING"));
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error().error, errc::timeout);
    EXPECT_FALSE(log.empty()); // why it could not connect
}

TEST(RedisLocalTest, RequestSentBeforeTheConnectionWasLostFailsAndTheNextReconnects) {
    const RedisTestServer server([](const Command& command) -> std::optional<Answer> {
        if (command.args.front() == "GET" && command.args.at(1) == "lost") {
            return RedisTestServer::Drop{};
        }
        return std::nullopt;
    });
    const IOContext context;
    const auto client = make_client(context, server, {.reconnect_wait = 20ms});

    const auto lost = execute(context, client, RedisRequest("GET", "lost"));
    ASSERT_FALSE(lost);
    EXPECT_EQ(lost.error().error, errc::connection_lost);

    const auto next = execute(context, client, RedisRequest("SET", "key", "value"));
    ASSERT_TRUE(next) << next.error().error.message();
    EXPECT_EQ(server.connections(), 2u);
    EXPECT_EQ(server.commands("GET").size(), 1u); // never sent again
}

TEST(RedisLocalTest, CloseAbortsWaitingRequestsAndLaterOnes) {
    const RedisTestServer server([](const Command& command) { return hang_on(command, "SLOW"); });
    const IOContext context;
    const auto client = make_client(context, server);

    std::optional<RedisResult> slow;
    client.execute(RedisRequest("SLOW"), [&slow](RedisResult result) { slow = std::move(result); });
    ASSERT_TRUE(wait_for_commands(context, server, "SLOW"));
    client.close();
    ASSERT_TRUE(run_until(context, [&slow] { return slow.has_value(); }));
    ASSERT_FALSE(*slow);
    EXPECT_EQ(slow->error().error, errc::aborted);

    const auto later = execute(context, client, RedisRequest("PING"));
    ASSERT_FALSE(later);
    EXPECT_EQ(later.error().error, errc::aborted);
}

TEST(RedisLocalTest, CloseFromAHandlerAbortsTheOtherRequests) {
    const RedisTestServer server([](const Command& command) { return hang_on(command, "SLOW"); });
    const IOContext context;
    const auto client = make_client(context, server);

    std::optional<RedisResult> slow;
    bool pinged = false;
    client.execute(RedisRequest("PING"), [&client, &pinged](const RedisResult& result) {
        pinged = result.has_value();
        client.close();
    });
    client.execute(RedisRequest("SLOW"), [&slow](RedisResult result) { slow = std::move(result); });

    ASSERT_TRUE(run_until(context, [&slow] { return slow.has_value(); }));
    EXPECT_TRUE(pinged);
    ASSERT_FALSE(*slow);
    EXPECT_EQ(slow->error().error, errc::aborted);
}

TEST(RedisLocalTest, DestroyedClientNeverCallsBack) {
    const RedisTestServer server([](const Command& command) { return hang_on(command, "SLOW"); });
    const IOContext context;
    std::optional<RedisClient> client = make_client(context, server, {.request_timeout = 100ms});

    bool called = false;
    client->execute(RedisRequest("SLOW"), [&called](const RedisResult&) { called = true; });
    ASSERT_TRUE(wait_for_commands(context, server, "SLOW"));
    client.reset();
    run_for(context, 300ms);
    EXPECT_FALSE(called);
}

TEST(RedisLocalTest, RequestsFromAnotherThreadCompleteInOrder) {
    const RedisTestServer server;
    const IOContext context;
    const auto client = make_client(context, server);

    constexpr int count = 20;
    std::vector<std::int64_t> values;
    std::jthread sender([&client, &values] {
        for (int i = 0; i < count; ++i) {
            client.execute(RedisRequest("INCR", "counter"), [&values](const RedisResult& result) {
                values.push_back(result ? (*result)[0].integer().value_or(-1) : -1);
            });
        }
    });
    ASSERT_TRUE(run_until(context, [&values] { return values.size() == count; }));
    for (int i = 0; i < count; ++i) {
        EXPECT_EQ(values[static_cast<std::size_t>(i)], i + 1);
    }
}

TEST(RedisLocalTest, MovedClientKeepsWorking) {
    const RedisTestServer server;
    const IOContext context;
    auto first = make_client(context, server);
    const RedisClient client(std::move(first));

    const auto result = execute(context, client, RedisRequest("PING"));
    ASSERT_TRUE(result);
    EXPECT_EQ((*result)[0].text().value(), "PONG");
}

TEST(RedisLocalTest, MessagesOnSubscribedChannelsAndPatternsReachTheHandler) {
    RedisTestServer server;
    const IOContext context;
    const auto client = make_client(context, server);

    std::vector<Received> received;
    client.on_message([&received](const std::expected<RedisMessage, RedisFailure>& message) {
        ASSERT_TRUE(message);
        received.push_back({std::string(message->channel), std::string(message->payload), std::string(message->pattern)});
    });
    client.subscribe({"trades"});
    client.psubscribe({"book.*"});
    ASSERT_TRUE(wait_for_commands(context, server, "SUBSCRIBE"));
    ASSERT_TRUE(wait_for_commands(context, server, "PSUBSCRIBE"));

    server.publish("trades", "t1");
    server.publish("book.BTCUSDT", "b1");
    server.publish("quotes", "never");
    ASSERT_TRUE(run_until(context, [&received] { return received.size() == 2; }));
    run_for(context, 50ms);

    ASSERT_EQ(received.size(), 2u);
    EXPECT_EQ(received[0].channel, "trades");
    EXPECT_EQ(received[0].payload, "t1");
    EXPECT_EQ(received[0].pattern, "");
    EXPECT_EQ(received[1].channel, "book.BTCUSDT");
    EXPECT_EQ(received[1].payload, "b1");
    EXPECT_EQ(received[1].pattern, "book.*");
}

TEST(RedisLocalTest, SubscriptionsAreRestoredAfterReconnecting) {
    RedisTestServer server;
    const IOContext context;
    const auto client = make_client(context, server, {.reconnect_wait = 20ms});

    std::vector<Received> received;
    client.on_message([&received](const std::expected<RedisMessage, RedisFailure>& message) {
        ASSERT_TRUE(message);
        received.push_back({std::string(message->channel), std::string(message->payload), {}});
    });
    client.subscribe({"trades", "quotes"});
    client.unsubscribe({"quotes"});
    ASSERT_TRUE(wait_for_commands(context, server, "UNSUBSCRIBE"));

    server.drop();
    ASSERT_TRUE(wait_for_commands(context, server, "SUBSCRIBE", 2));
    const auto again = server.commands("SUBSCRIBE").back();
    EXPECT_EQ(again.connection, 1u);
    EXPECT_EQ(again.args, (std::vector<std::string>{"SUBSCRIBE", "trades"}));

    server.publish("trades", "after");
    ASSERT_TRUE(run_until(context, [&received] { return !received.empty(); }));
    EXPECT_EQ(received.front().payload, "after");
}

TEST(RedisLocalTest, RefusedSubscriptionReachesTheHandler) {
    const RedisTestServer server([](const Command& command) -> std::optional<Answer> {
        if (command.args.front() == "SUBSCRIBE" && command.args.at(1) == "secret") {
            return RedisTestServer::Send{"-NOPERM No permissions to access a channel\r\n"};
        }
        return std::nullopt;
    });
    const IOContext context;
    const auto client = make_client(context, server);

    std::optional<RedisFailure> refused;
    client.on_message([&refused](std::expected<RedisMessage, RedisFailure> message) {
        if (!message) {
            refused = std::move(message.error());
        }
    });
    client.subscribe({"secret"});
    ASSERT_TRUE(run_until(context, [&refused] { return refused.has_value(); }));
    EXPECT_EQ(refused->error, errc::server_error);
    EXPECT_EQ(refused->detail, "NOPERM No permissions to access a channel");

    // The connection goes on.
    const auto result = execute(context, client, RedisRequest("PING"));
    ASSERT_TRUE(result);
}

TEST(RedisLocalTest, TlsChecksTheCertificateAndSendsTheHostName) {
    const auto certificate = make_localhost_certificate();
    const RedisTestServer server(certificate);
    const IOContext context;
    const auto client = make_client(context, server, {.tls = true, .ca_certificates = certificate.cert_pem});

    const auto result = execute(context, client, RedisRequest("PING"));
    ASSERT_TRUE(result) << result.error().error.message();
    EXPECT_EQ((*result)[0].text().value(), "PONG");
    EXPECT_EQ(server.server_names(), (std::vector<std::string>{"localhost"}));
}

TEST(RedisLocalTest, TlsToAnAddressSendsNoNameAndFailsAgainstACertificateForAName) {
    const auto certificate = make_localhost_certificate();
    const RedisTestServer server(certificate);
    const IOContext context;
    std::vector<std::string> log;
    const auto client = make_client(context, RedisEndpoint{.host = "127.0.0.1", .port = server.port()}, {
        .tls = true,
        .ca_certificates = certificate.cert_pem,
        .request_timeout = 500ms,
        .reconnect_wait = 50ms,
        .log = [&log](const std::string_view line) { log.emplace_back(line); },
    });

    const auto result = execute(context, client, RedisRequest("PING"));
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error().error, errc::timeout);
    EXPECT_GE(server.connections(), 1u);
    EXPECT_TRUE(server.commands().empty());
    EXPECT_TRUE(server.server_names().empty());
    EXPECT_FALSE(log.empty());
}

TEST(RedisLocalTest, TlsWithAnUntrustedCertificateNeverConnects) {
    const auto certificate = make_localhost_certificate();
    const auto other = make_localhost_certificate();
    const RedisTestServer server(certificate);
    const IOContext context;
    const auto client = make_client(context, server, {.tls = true, .ca_certificates = other.cert_pem, .request_timeout = 500ms});

    const auto result = execute(context, client, RedisRequest("PING"));
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error().error, errc::timeout);
    EXPECT_TRUE(server.commands().empty());
}

TEST(RedisLocalTest, CreateFailsWhenThePinnedCertificatesAreInvalid) {
    const IOContext context;
    const auto client = RedisClient::create(context, {}, {.tls = true, .ca_certificates = "not a certificate"});
    ASSERT_FALSE(client);
    EXPECT_EQ(client.error(), errc::ca_certificates_invalid);
}
