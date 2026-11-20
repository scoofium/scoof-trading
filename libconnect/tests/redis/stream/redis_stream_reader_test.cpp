// Tests for RedisStreamReader against a local Redis-speaking server, so they need neither Redis
// nor internet access.

#include <chrono>
#include <cstddef>
#include <functional>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include "RedisTestServer.h"
#include "connect/io/IOContext.h"
#include "connect/redis/RedisClient.h"
#include "connect/redis/error/RedisError.h"
#include "connect/redis/stream/RedisStreamReader.h"

namespace {
    using scoof::io::IOContext;
    using scoof::redis::RedisClient;
    using scoof::redis::RedisEndpoint;
    using scoof::redis::RedisFailure;
    using scoof::redis::RedisOptions;
    using scoof::redis::RedisRequest;
    using scoof::redis::RedisResult;
    using scoof::redis::RedisStreamCallbacks;
    using scoof::redis::RedisStreamEntry;
    using scoof::redis::RedisStreamReader;
    using scoof::redis::RedisStreamReaderOptions;
    using scoof::redis::errc;
    using scoof::test::RedisTestServer;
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

    void run_for(const IOContext& context, const std::chrono::milliseconds duration) {
        const bool never = run_until(context, [] { return false; }, duration);
        EXPECT_FALSE(never);
    }

    RedisEndpoint endpoint_of(const RedisTestServer& server) {
        return {.host = "localhost", .port = server.port()};
    }

    // Adds `count` entries {"n": first, first + 1, ...} to `key` and waits until they are in.
    void add_entries(RedisTestServer& server, const std::string& key, const std::size_t count, const std::size_t first = 1) {
        const std::size_t before = server.added().size();
        for (std::size_t i = 0; i < count; ++i) {
            server.add(key, {"n", std::to_string(first + i)});
        }
        while (server.added().size() < before + count) {
            std::this_thread::sleep_for(1ms);
        }
    }

    // What a test keeps of the reader's callbacks.
    struct Log final {
        std::vector<std::string> ids;
        std::vector<std::string> values; // of each entry's "n"
        std::size_t live_after{0};       // entries before on_live; set once it is called
        bool live{false};
        std::vector<RedisFailure> errors;

        [[nodiscard]]
        RedisStreamCallbacks callbacks() {
            return {
                .on_entries = [this](const std::span<const RedisStreamEntry> entries) {
                    for (const auto& entry: entries) {
                        ids.emplace_back(entry.id());
                        values.emplace_back(entry.find("n").value_or("?"));
                    }
                },
                .on_live = [this] {
                    EXPECT_FALSE(live) << "on_live called twice";
                    live = true;
                    live_after = ids.size();
                },
                .on_error = [this](const RedisFailure& failure) { errors.push_back(failure); },
            };
        }

        [[nodiscard]]
        std::vector<std::string> expected_values(const std::size_t first, const std::size_t count) const {
            std::vector<std::string> result;
            for (std::size_t i = 0; i < count; ++i) {
                result.push_back(std::to_string(first + i));
            }
            return result;
        }
    };

    RedisStreamReader make_reader(const IOContext& context, const RedisTestServer& server, const std::string& key, RedisStreamReaderOptions reader, RedisStreamCallbacks callbacks, RedisOptions options = {}) {
        auto result = RedisStreamReader::create(context, endpoint_of(server), std::move(options), key, std::move(reader), std::move(callbacks));
        if (!result) {
            throw std::system_error(result.error());
        }
        return std::move(*result);
    }
}

TEST(RedisStreamReaderTest, HistoryIsReadInPagesThenNewEntriesFollow) {
    RedisTestServer server;
    add_entries(server, "fills", 25);
    const IOContext context;
    Log log;
    const auto reader = make_reader(context, server, "fills", {.count = 10, .block = 200ms}, log.callbacks());

    ASSERT_TRUE(run_until(context, [&log] { return log.live; }));
    EXPECT_EQ(log.live_after, 25u);
    EXPECT_EQ(log.values, log.expected_values(1, 25));
    EXPECT_EQ(server.commands("XRANGE").size(), 3u);

    add_entries(server, "fills", 2, 26);
    ASSERT_TRUE(run_until(context, [&log] { return log.values.size() == 27; }));
    EXPECT_EQ(log.values, log.expected_values(1, 27));
    EXPECT_EQ(reader.last_id(), server.added().back());
    EXPECT_TRUE(log.errors.empty());
}

TEST(RedisStreamReaderTest, StartingAtDollarSkipsTheHistory) {
    RedisTestServer server;
    add_entries(server, "fills", 3);
    const IOContext context;
    Log log;
    const auto reader = make_reader(context, server, "fills", {.after = "$", .block = 200ms}, log.callbacks());

    ASSERT_TRUE(run_until(context, [&log] { return log.live; }));
    EXPECT_EQ(reader.last_id(), server.added().back());
    EXPECT_EQ(server.commands("XREVRANGE").size(), 1u);
    EXPECT_TRUE(server.commands("XRANGE").empty());

    add_entries(server, "fills", 2, 4);
    ASSERT_TRUE(run_until(context, [&log] { return log.values.size() == 2; }));
    EXPECT_EQ(log.values, log.expected_values(4, 2));
}

TEST(RedisStreamReaderTest, StartingAfterAnIdCarriesOnFromThere) {
    RedisTestServer server;
    add_entries(server, "fills", 5);
    const IOContext context;
    Log log;
    const auto reader = make_reader(context, server, "fills", {.after = server.added()[2], .block = 200ms}, log.callbacks());

    ASSERT_TRUE(run_until(context, [&log] { return log.live; }));
    EXPECT_EQ(log.values, log.expected_values(4, 2));
}

TEST(RedisStreamReaderTest, StreamThatDoesNotExistYetGoesLiveAtOnce) {
    RedisTestServer server;
    const IOContext context;
    Log log;
    const auto reader = make_reader(context, server, "fills", {.block = 200ms}, log.callbacks());

    ASSERT_TRUE(run_until(context, [&log] { return log.live; }));
    EXPECT_EQ(log.live_after, 0u);
    EXPECT_EQ(reader.last_id(), "0");

    add_entries(server, "fills", 1);
    ASSERT_TRUE(run_until(context, [&log] { return log.values.size() == 1; }));
    EXPECT_EQ(reader.last_id(), server.added().back());
}

TEST(RedisStreamReaderTest, ReadThatRunsOutIsSentAgain) {
    RedisTestServer server;
    const IOContext context;
    Log log;
    const auto reader = make_reader(context, server, "fills", {.block = 50ms}, log.callbacks());

    ASSERT_TRUE(run_until(context, [&server] { return server.commands("XREAD").size() >= 4; }));
    EXPECT_TRUE(log.errors.empty());
    for (const auto& read: server.commands("XREAD")) {
        EXPECT_EQ(read.args, (std::vector<std::string>{"XREAD", "COUNT", "1000", "BLOCK", "50", "STREAMS", "fills", "0"}));
    }

    add_entries(server, "fills", 1);
    ASSERT_TRUE(run_until(context, [&log] { return log.values.size() == 1; }));
}

TEST(RedisStreamReaderTest, ReadingCarriesOnAfterTheConnectionIsLost) {
    RedisTestServer server;
    add_entries(server, "fills", 3);
    const IOContext context;
    Log log;
    const auto reader = make_reader(context, server, "fills", {.block = 5s, .retry_wait = 20ms}, log.callbacks(), {.reconnect_wait = 20ms});

    ASSERT_TRUE(run_until(context, [&log] { return log.live; }));
    ASSERT_TRUE(run_until(context, [&server] { return !server.commands("XREAD").empty(); }));
    server.drop();
    add_entries(server, "fills", 2, 4);

    ASSERT_TRUE(run_until(context, [&log] { return log.values.size() == 5; }));
    EXPECT_EQ(log.values, log.expected_values(1, 5));
    ASSERT_FALSE(log.errors.empty());
    EXPECT_EQ(log.errors.front().error, errc::connection_lost);
    EXPECT_EQ(server.connections(), 2u);
}

TEST(RedisStreamReaderTest, ErrorReplyIsReportedAndTriedAgain) {
    int refused = 0;
    RedisTestServer server([&refused](const Command& command) -> std::optional<Answer> {
        if (command.args.front() == "XRANGE" && refused++ == 0) {
            return RedisTestServer::Send{"-LOADING Redis is loading the dataset in memory\r\n"};
        }
        return std::nullopt;
    });
    add_entries(server, "fills", 2);
    const IOContext context;
    Log log;
    const auto reader = make_reader(context, server, "fills", {.block = 200ms, .retry_wait = 20ms}, log.callbacks());

    ASSERT_TRUE(run_until(context, [&log] { return log.live; }));
    ASSERT_EQ(log.errors.size(), 1u);
    EXPECT_EQ(log.errors.front().error, errc::server_error);
    EXPECT_EQ(log.errors.front().detail, "LOADING Redis is loading the dataset in memory");
    EXPECT_EQ(log.values, log.expected_values(1, 2));
}

TEST(RedisStreamReaderTest, ReaderMayBeDestroyedFromItsCallback) {
    RedisTestServer server;
    add_entries(server, "fills", 3);
    const IOContext context;
    std::optional<RedisStreamReader> reader;
    std::size_t calls = 0;
    reader = make_reader(context, server, "fills", {.count = 1, .block = 50ms}, {
        .on_entries = [&](std::span<const RedisStreamEntry>) {
            ++calls;
            reader.reset();
        },
    });

    ASSERT_TRUE(run_until(context, [&calls] { return calls == 1; }));
    run_for(context, 200ms);
    EXPECT_EQ(calls, 1u);
    EXPECT_FALSE(reader);
}

TEST(RedisStreamReaderTest, EntriesAddedByAClientReachTheReader) {
    RedisTestServer server;
    const IOContext context;
    std::vector<std::pair<std::string, std::string>> fields;
    const auto reader = make_reader(context, server, "orders", {.block = 200ms}, {
        .on_entries = [&fields](const std::span<const RedisStreamEntry> entries) {
            for (const auto& entry: entries) {
                for (std::size_t i = 0; i < entry.size(); ++i) {
                    fields.emplace_back(entry.name(i), entry.value(i));
                }
            }
        },
    });
    auto writer = RedisClient::create(context, endpoint_of(server));
    ASSERT_TRUE(writer);

    std::optional<RedisResult> added;
    writer->execute(RedisRequest("XADD", "orders", "MAXLEN", "~", 1000, "*", "side", "buy", "price", 101.5), [&added](RedisResult result) {
        added = std::move(result);
    });
    ASSERT_TRUE(run_until(context, [&fields] { return fields.size() == 2; }));
    ASSERT_TRUE(added && *added);
    EXPECT_EQ((**added)[0].text().value(), reader.last_id());
    EXPECT_EQ(fields, (std::vector<std::pair<std::string, std::string>>{{"side", "buy"}, {"price", "101.5"}}));
}
