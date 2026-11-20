// Tests for CollectorPublisher against a local Redis-speaking server: the heartbeat, the freshness
// of each instrument's data and the counters it writes, and how it behaves when Redis does not
// keep up or refuses.

#include <atomic>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include "RedisTestServer.h"
#include "adapter/common/feed/FeedData.h"
#include "adapter/common/feed/MarketFeedStats.h"
#include "collector/MarketCollector.h"
#include "collector/redis/CollectorPublisher.h"
#include "collector/redis/CollectorPublisherConfig.h"
#include "connect/io/IOContext.h"
#include "connect/redis/RedisClient.h"
#include "model/tick/QuoteTick.h"
#include "output/report/RecordingReporter.h"
#include "output/report/ReportLevel.h"
#include "support/collector_test_support.h"

namespace {
    using namespace std::chrono_literals;
    using namespace scoof;
    using collector::MarketCollector;
    using collector::CollectorPublisher;
    using collector::CollectorPublisherConfig;
    using collector::test::SOL;
    using collector::test::SOL_PERPETUAL;
    using collector::test::SOL_SPEC;
    using test::RedisTestServer;

    // When the recording started, and when it is written, by the publisher's clock.
    constexpr auto STARTED = 1'000'000ms;

    // How the server answers the commands the publisher sends, which it does not know itself.
    enum class Mode {
        answer,
        refuse,
        hang,
    };

    // The value following `name` among a command's arguments, from the third on: a hash's
    // field, or an entry's.
    std::optional<std::string> field(const RedisTestServer::Command& command, const std::string_view name) {
        for (std::size_t i = 2; i + 1 < command.args.size(); i += 1) {
            if (command.args[i] == name) {
                return command.args[i + 1];
            }
        }
        return std::nullopt;
    }

    class CollectorPublisherTest: public testing::Test {
    protected:
        CollectorPublisherTest():
            _server([this](const RedisTestServer::Command& command) -> std::optional<RedisTestServer::Answer> {
                const std::string& name = command.args.front();
                if (name != "XADD" && name != "HSET" && name != "SADD" && name != "PEXPIRE") {
                    return std::nullopt;
                }
                switch (mode.load()) {
                    case Mode::answer: return RedisTestServer::Send{":1\r\n"};
                    case Mode::refuse: return RedisTestServer::Send{"-WRONGTYPE Operation against a key holding the wrong kind of value\r\n"};
                    case Mode::hang:   return RedisTestServer::Hang{};
                }
                return std::nullopt;
            }),
            _client(make_client()) {
            // Quotes and trades of SOL: added, so watched, never started, so nothing is written.
            if (!market.add(SOL_PERPETUAL, adapter::FeedData::Quotes) || !market.add(SOL_PERPETUAL, adapter::FeedData::Trades)) {
                throw std::logic_error("the collector would not take SOL");
            }
        }

        void TearDown() override {
            _publisher.reset();
            std::filesystem::remove_all(directory);
        }

        CollectorPublisher& publisher(CollectorPublisherConfig config = {}) {
            _publisher = std::make_unique<CollectorPublisher>(
                _context, _client, market, [this] { return feed; }, reporter, std::move(config), [this] { return now; });
            return *_publisher;
        }

        // The commands of `name` to the key `key`, once there are `count` of them, or after a few
        // seconds; those there are.
        std::vector<RedisTestServer::Command> wait_for(const std::string_view name, const std::string_view key, const std::size_t count = 1) {
            const auto of_key = [&] {
                std::vector<RedisTestServer::Command> out;
                for (auto& command: _server.commands(name)) {
                    if (command.args.size() > 1 && command.args[1] == key) {
                        out.push_back(std::move(command));
                    }
                }
                return out;
            };
            static_cast<void>(poll_until([&] { return of_key().size() >= count; }));
            return of_key();
        }

        // Polls the loop until `done`, or for at most a few seconds.
        bool poll_until(const std::function<bool()>& done) {
            const auto end = std::chrono::steady_clock::now() + 5s;
            while (!done()) {
                if (std::chrono::steady_clock::now() > end) {
                    return false;
                }
                if (_context.poll() == 0) {
                    std::this_thread::sleep_for(1ms);
                }
            }
            return true;
        }

        std::atomic<Mode> mode{Mode::answer};
        std::filesystem::path directory = collector::test::temp_directory("collector_publisher");
        MarketCollector market{{.directory = directory}};
        adapter::MarketFeedStats feed{.quotes = 7, .trades = 3, .books = 0, .disconnects = 1};
        std::chrono::milliseconds now = STARTED;
        output::RecordingReporter reporter;

        [[nodiscard]]
        std::vector<std::string> infos() const {
            return reporter.lines(output::ReportLevel::info);
        }

        [[nodiscard]]
        std::vector<std::string> errors() const {
            return reporter.lines(output::ReportLevel::error);
        }

    private:
        redis::RedisClient make_client() {
            auto client = redis::RedisClient::create(_context, {.host = "localhost", .port = _server.port()});
            if (!client) {
                throw std::runtime_error(client.error().message());
            }
            return std::move(*client);
        }

        const io::IOContext _context;
        RedisTestServer _server;
        redis::RedisClient _client;
        std::unique_ptr<CollectorPublisher> _publisher;
    };
}

TEST_F(CollectorPublisherTest, TheHeartbeatSaysWhatTheRecordingIsAndExpires) {
    publisher({.heartbeat_ttl = 15s, .meta = {{"venue", "bybit"}}}).publish();
    const auto beats = wait_for("HSET", "collector:heartbeat");
    ASSERT_EQ(beats.size(), 1u);
    EXPECT_EQ(field(beats[0], "venue"), "bybit");
    EXPECT_EQ(field(beats[0], "started"), "1000000");
    EXPECT_EQ(field(beats[0], "ts"), "1000000");
    EXPECT_EQ(field(beats[0], "quotes"), "7"); // the feed's counters
    EXPECT_EQ(field(beats[0], "disconnects"), "1");
    EXPECT_EQ(field(beats[0], "recorded"), "0"); // and the collector's
    const auto expiry = wait_for("PEXPIRE", "collector:heartbeat");
    ASSERT_EQ(expiry.size(), 1u);
    EXPECT_EQ(expiry[0].args, (std::vector<std::string>{"PEXPIRE", "collector:heartbeat", "15000"}));

    // The counters, for charts, as a stream of their own.
    const auto counters = wait_for("XADD", "collector:counters");
    ASSERT_EQ(counters.size(), 1u);
    EXPECT_EQ(counters[0].args[2], "MAXLEN");
    EXPECT_EQ(field(counters[0], "trades"), "3");
    EXPECT_TRUE(errors().empty());
}

TEST_F(CollectorPublisherTest, EachKindOfDataSaysHowFreshItIs) {
    auto& published = publisher({.stale_after = 60s});
    // A quote received at the start, read 70 seconds after: past its time, stale. No trade.
    market.record(QuoteTick::from(SOL, scoof::Price(142500, 3), scoof::Price(142510, 3), scoof::Quantity(10, 1), scoof::Quantity(10, 1), STARTED, STARTED).value());
    now = STARTED + 70s;
    published.publish();

    const auto quotes = wait_for("HSET", "collector:freshness:SOLUSDT-LINEAR.BYBIT:quotes");
    ASSERT_EQ(quotes.size(), 1u);
    EXPECT_EQ(field(quotes[0], "instrument"), "SOLUSDT-LINEAR.BYBIT");
    EXPECT_EQ(field(quotes[0], "data"), "quotes");
    EXPECT_EQ(field(quotes[0], "items"), "1");
    EXPECT_EQ(field(quotes[0], "last"), "1000000");
    EXPECT_EQ(field(quotes[0], "age_ms"), "70000");
    EXPECT_EQ(field(quotes[0], "stale"), "1");

    // Trades may be quiet that long: their age, since the start as none came, and no verdict.
    const auto trades = wait_for("HSET", "collector:freshness:SOLUSDT-LINEAR.BYBIT:trades");
    ASSERT_EQ(trades.size(), 1u);
    EXPECT_EQ(field(trades[0], "items"), "0");
    EXPECT_EQ(field(trades[0], "last"), ""); // written over, as the hash had one before
    EXPECT_EQ(field(trades[0], "age_ms"), "70000");
    EXPECT_EQ(field(trades[0], "stale"), "");

    const auto members = wait_for("SADD", "collector:freshness", 2);
    ASSERT_EQ(members.size(), 2u);

    // A fresh one is no longer stale.
    market.record(QuoteTick::from(SOL, scoof::Price(142500, 3), scoof::Price(142510, 3), scoof::Quantity(10, 1), scoof::Quantity(10, 1), now - 2s, now - 2s).value());
    published.publish();
    const auto again = wait_for("HSET", "collector:freshness:SOLUSDT-LINEAR.BYBIT:quotes", 2);
    ASSERT_EQ(again.size(), 2u);
    EXPECT_EQ(field(again[1], "items"), "2");
    EXPECT_EQ(field(again[1], "age_ms"), "2000");
    EXPECT_EQ(field(again[1], "stale"), "0");
}

TEST_F(CollectorPublisherTest, OnceStartedItWritesEveryInterval) {
    publisher({.prefix = "rec-a", .every = 20ms}).start();
    EXPECT_EQ(wait_for("HSET", "rec-a:heartbeat", 3).size(), 3u);
    EXPECT_GE(wait_for("PEXPIRE", "rec-a:heartbeat", 3).size(), 3u);
}

TEST_F(CollectorPublisherTest, ARedisThatDoesNotAnswerIsNotWaitedFor) {
    mode = Mode::hang;
    auto& published = publisher({.max_pending = 2});
    for (int i = 0; i < 5; ++i) {
        published.publish();
    }
    EXPECT_EQ(published.stats().sent, 2u);
    EXPECT_EQ(published.stats().dropped, 3u);
    ASSERT_EQ(errors().size(), 1u); // told once
    EXPECT_EQ(errors()[0], "redis: 2 requests unanswered; dropping what comes until they are");
}

TEST_F(CollectorPublisherTest, ARefusalIsToldOnce) {
    mode = Mode::refuse;
    auto& published = publisher();
    published.publish();
    published.publish();
    ASSERT_TRUE(poll_until([&] { return published.stats().failed == 2; }));
    ASSERT_EQ(errors().size(), 1u);
    EXPECT_TRUE(errors()[0].starts_with("redis: a command was refused: WRONGTYPE")) << errors()[0];

    mode = Mode::answer;
    published.publish();
    ASSERT_TRUE(poll_until([&] { return !infos().empty(); }));
    EXPECT_EQ(infos().back(), "redis: publishing again");
}
