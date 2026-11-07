// Tests for RedisPublisher against a local Redis-speaking server: what it writes for fills,
// positions and equity, and how it behaves when Redis does not keep up or refuses.

#include <atomic>
#include <chrono>
#include <cstddef>
#include <format>
#include <functional>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include "RedisTestServer.h"
#include "connect/redis/RedisClient.h"
#include "engine/execution/ExecutionClient.h"
#include "engine/strategy/StrategyValue.h"
#include "engine/time/ManualClock.h"
#include "io/IOContext.h"
#include "model/domain/Currency.h"
#include "model/domain/Identifier.h"
#include "model/domain/InstrumentId.h"
#include "model/domain/Money.h"
#include "model/domain/Price.h"
#include "model/domain/Quantity.h"
#include "model/instrument/CryptoPerpetual.h"
#include "model/instrument/Instruments.h"
#include "model/order/Order.h"
#include "model/order/OrderParams.h"
#include "model/order/event/OrderAccepted.h"
#include "model/order/event/OrderFilled.h"
#include "model/position/PositionSide.h"
#include "model/position/PositionSnapshot.h"
#include "model/tick/AggressorSide.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"
#include "robot/Robot.h"
#include "robot/redis/RedisAddon.h"
#include "robot/redis/RedisPublisher.h"
#include "robot/setup/RobotRun.h"
#include "robot/setup/TradingPlan.h"
#include "robot/strategy/StrategyFactory.h"
#include "robot/report/RecordingReporter.h"

namespace {
    using namespace std::chrono_literals;
    using namespace scoof;
    using robot::RecordingReporter;
    using robot::RedisPublisher;
    using robot::RedisPublisherConfig;
    using robot::ReportLevel;
    using scoof::StrategyValue;
    using test::RedisTestServer;

    constexpr std::string_view BTC = "BTCUSDT-LINEAR.BYBIT"; // prices at 0.1, sizes at 0.001
    constexpr auto EVERY = 1000ms;

    const Currency& usdt() {
        static const Currency currency = *Currency::from(8, "USDT");
        return currency;
    }

    Instruments instruments() {
        Instruments out;
        const auto spec = *InstrumentSpec::from(*InstrumentId::from(BTC), Price<>(1, 1), Quantity<>(1, 3), Quantity<>(1, 3));
        out.add(Instrument(*CryptoPerpetual::from(spec, *Currency::from(8, "BTC"), usdt(), usdt())));
        return out;
    }

    // A venue that does nothing with what it is sent: the tests report what becomes of it.
    class SilentClient final: public ExecutionClient {
    public:
        SilentClient():
            ExecutionClient("BYBIT", "BYBIT") {}

        void start() override {}
        void stop() override {}
        void reset() override {}
        void submit(const Order&) override {}
        void modify(const Order&, const ModifyOrder&) override {}
        void cancel(const Order&) override {}
    };

    // How the server answers the commands the publisher sends; the built-in XADD knows nothing
    // of MAXLEN, and HSET and SADD it does not know at all.
    enum class Mode {
        answer,
        refuse,
        hang,
    };

    // The value following `name` among a command's arguments, from `from` on.
    std::optional<std::string> after(const std::vector<std::string>& args, const std::string_view name, const std::size_t from = 0) {
        for (std::size_t i = from; i + 1 < args.size(); ++i) {
            if (args[i] == name) {
                return args[i + 1];
            }
        }
        return std::nullopt;
    }

    class RedisPublisherTest: public ::testing::Test {
    protected:
        RedisPublisherTest():
            _server([this](const RedisTestServer::Command& command) -> std::optional<RedisTestServer::Answer> {
                const std::string& name = command.args.front();
                if (name != "XADD" && name != "HSET" && name != "SADD") {
                    return std::nullopt;
                }
                switch (mode.load()) {
                    case Mode::answer: return RedisTestServer::Send{":1\r\n"};
                    case Mode::refuse: return RedisTestServer::Send{"-WRONGTYPE Operation against a key holding the wrong kind of value\r\n"};
                    case Mode::hang:   return RedisTestServer::Hang{};
                }
                return std::nullopt;
            }),
            _client(make_client()),
            _node(_clock, {}, instruments()) {
            if (!_node.execution().register_client(std::make_unique<SilentClient>()) || !_node.execution().start()) {
                throw std::logic_error("the execution engine would not start");
            }
        }

        RedisPublisher& publisher(RedisPublisherConfig config = {.every = EVERY}) {
            _publisher = std::make_unique<RedisPublisher>(_node, _client, reporter, std::move(config));
            return *_publisher;
        }

        // An order of `owner` filled at once: a buy of `quantity` thousandths at `price` tenths.
        void buy(const std::string_view id, const std::uint64_t quantity, const std::int64_t price, const std::string_view owner = "ema") {
            const InstrumentSpec& spec = spec_of(*_node.instruments().find(BTC));
            auto order = Order::from(spec, OrderParams{.client_order_id = *ClientOrderId::from(id), .side = OrderSide::Buy, .type = OrderType::Market, .quantity = Quantity<>(quantity, 3),
                                                      .time_in_force = TimeInForce::ImmediateOrCancel}, 0ms);
            ASSERT_TRUE(order);
            ASSERT_TRUE(_node.execution().submit(std::move(*order), owner));
            const auto venue_id = *VenueOrderId::from(std::string("v-") + std::string(id));
            ASSERT_TRUE(_node.execution().process(OrderAccepted{.client_order_id = *ClientOrderId::from(id), .venue_order_id = venue_id, .ts_venue = 1ms, .ts_local = 1ms}));
            ASSERT_TRUE(_node.execution().process(OrderFilled{.client_order_id = *ClientOrderId::from(id),
                                                              .venue_order_id = venue_id,
                                                              .instrument_id = *InstrumentId::from(BTC),
                                                              .trade_id = *TradeId::from(std::string("t-") + std::string(id)),
                                                              .side = OrderSide::Buy,
                                                              .last_quantity = Quantity<>(quantity, 3),
                                                              .last_price = Price<>(price, 1),
                                                              .commission = Money<>(10, 8),
                                                              .commission_currency = usdt(),
                                                              .ts_venue = 2ms,
                                                              .ts_local = 3ms}));
        }

        // A long of 0.001 entered at 67000.0, as the venue reports it on syncing.
        [[nodiscard]]
        bool snapshot_long() {
            return _node.execution().process(PositionSnapshot{.instrument_id = *InstrumentId::from(BTC), .side = PositionSide::Long, .quantity = Quantity<>(1, 3),
                                                              .entry_price = Price<>(670000, 1), .ts_venue = 1ms, .ts_local = 1ms});
        }

        // An addon of redis_addon() for the test's server and node, on the test's loop, of a run
        // of the test's plan.
        std::unique_ptr<robot::RobotAddon> addon(const std::string& prefix) {
            const auto factory = robot::redis_addon(_context, {.host = "localhost", .port = _server.port()}, {}, {.prefix = prefix, .every = EVERY});
            return factory(_node, _run, reporter);
        }

        // `strategy` shows `value` by `name`, as Strategy::publish_value() puts it on the bus.
        void show(const std::string_view strategy, const std::string_view name, const StrategyValue::Value value) {
            static_cast<void>(_node.bus().publish(std::format("strategy.{}.{}", strategy, name), StrategyValue{.strategy = strategy, .name = name, .value = value, .ts = _clock.now()}));
        }

        // Flat, as the venue reports it on syncing.
        [[nodiscard]]
        bool snapshot_flat() {
            return _node.execution().process(PositionSnapshot{.instrument_id = *InstrumentId::from(BTC), .side = PositionSide::Flat, .quantity = Quantity<>(0, 3), .ts_venue = 1ms,
                                                              .ts_local = 1ms});
        }

        void drop_publisher() {
            _publisher.reset();
        }

        void quote(const std::int64_t bid, const std::int64_t ask) {
            ASSERT_TRUE(_node.data().process(QuoteTick::from(*InstrumentId::from(BTC), scoof::Price<>(bid, 1), scoof::Price<>(ask, 1), scoof::Quantity<>(1000, 3), scoof::Quantity<>(1000, 3), 5ms, 5ms).value()));
        }

        // Moves the node's time on by `by`, firing what is due.
        void advance(const std::chrono::milliseconds by) {
            _clock.advance_by(by);
        }

        // Polls the loop until the server has `count` commands of `name`, or for at most a few
        // seconds; those it has.
        std::vector<RedisTestServer::Command> wait_for(const std::string_view name, const std::size_t count = 1) {
            const auto end = std::chrono::steady_clock::now() + 5s;
            while (_server.commands(name).size() < count && std::chrono::steady_clock::now() < end) {
                if (_context.poll() == 0) {
                    std::this_thread::sleep_for(1ms);
                }
            }
            return _server.commands(name);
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

        void trade(const std::int64_t price, const std::uint64_t size, const std::chrono::milliseconds at) {
            ASSERT_TRUE(_node.data().process(*TradeTick::from(*InstrumentId::from(BTC), Price<>(price, 1), Quantity<>(size, 3), scoof::AggressorSide::Buyer,
                                                               std::format("t{}", at.count()), at, at)));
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

        // Polls the loop for `duration`.
        void poll_for(const std::chrono::milliseconds duration) {
            const auto end = std::chrono::steady_clock::now() + duration;
            while (std::chrono::steady_clock::now() < end) {
                if (_context.poll() == 0) {
                    std::this_thread::sleep_for(1ms);
                }
            }
        }

        std::atomic<Mode> mode{Mode::answer};
        RecordingReporter reporter;

    private:
        redis::RedisClient make_client() {
            auto client = redis::RedisClient::create(_context, {.host = "localhost", .port = _server.port()});
            if (!client) {
                throw std::system_error(client.error());
            }
            return std::move(*client);
        }

        io::IOContext _context;
        RedisTestServer _server;
        redis::RedisClient _client;
        ManualClock _clock;
        robot::Node _node;
        robot::StrategyFactory _factory{.name = "ema", .about = "", .params = {}, .needs = {}, .make = {}};
        robot::TradingPlan _plan{.strategy = &_factory, .instruments = {*InstrumentId::from(BTC)}};
        robot::RobotRun _run{.plan = _plan, .venue = "bybit", .environment = "demo", .started = 1700000000000ms};
        std::unique_ptr<RedisPublisher> _publisher;
    };
}

TEST_F(RedisPublisherTest, AFillGoesOutAsItComes) {
    static_cast<void>(publisher({.prefix = "bot", .every = EVERY, .max_len = 500}));
    buy("o-1", 2, 670005);

    const auto xadds = wait_for("XADD", "bot:fills");
    ASSERT_EQ(xadds.size(), 1u);
    const auto& args = xadds[0].args;
    ASSERT_GE(args.size(), 6u);
    EXPECT_EQ(args[1], "bot:fills");
    EXPECT_EQ(args[2], "MAXLEN");
    EXPECT_EQ(args[3], "~");
    EXPECT_EQ(args[4], "500");
    EXPECT_EQ(args[5], "*");
    EXPECT_EQ(after(args, "client_order_id", 6), "o-1");
    EXPECT_EQ(after(args, "venue_order_id", 6), "v-o-1");
    EXPECT_EQ(after(args, "instrument", 6), BTC);
    EXPECT_EQ(after(args, "side", 6), "buy");
    EXPECT_EQ(after(args, "quantity", 6), "0.002");
    EXPECT_EQ(after(args, "price", 6), "67000.5");
    EXPECT_EQ(after(args, "liquidity", 6), "taker");
    EXPECT_EQ(after(args, "commission", 6), "0.00000010");
    EXPECT_EQ(after(args, "commission_currency", 6), "USDT");
    EXPECT_EQ(after(args, "ts_venue", 6), "2");
    EXPECT_EQ(after(args, "strategy", 6), "ema");
}

TEST_F(RedisPublisherTest, PositionsAndEquityGoOutEveryInterval) {
    const auto& published = publisher();
    buy("o-1", 2, 670000);
    quote(670100, 670105);

    // Nothing but the fill before the interval is up.
    static_cast<void>(wait_for("XADD"));
    EXPECT_TRUE(wait_for("HSET", 0).empty());

    advance(EVERY);
    const auto hsets = wait_for("HSET");
    ASSERT_EQ(hsets.size(), 1u);
    const auto& position = hsets[0].args;
    EXPECT_EQ(position[1], std::string("scoof:position:") + std::string(BTC));
    EXPECT_EQ(after(position, "side", 2), "long");
    EXPECT_EQ(after(position, "quantity", 2), "0.002");
    EXPECT_EQ(after(position, "average_price", 2), "67000.0");
    EXPECT_EQ(after(position, "mark", 2), "67010.0"); // the bid, as a long closes there
    EXPECT_EQ(after(position, "unrealized_pnl", 2), "0.0200");
    EXPECT_EQ(after(position, "commissions", 2), "USDT=0.00000010");
    EXPECT_EQ(after(position, "fills", 2), "1");

    const auto sadds = wait_for("SADD", "scoof:positions");
    ASSERT_EQ(sadds.size(), 1u);
    EXPECT_EQ(sadds[0].args, (std::vector<std::string>{"SADD", "scoof:positions", std::string(BTC)}));

    const auto xadds = wait_for("XADD", "scoof:equity");
    ASSERT_EQ(xadds.size(), 1u);
    const auto& equity = xadds[0].args;
    EXPECT_EQ(equity[1], "scoof:equity");
    EXPECT_EQ(after(equity, "ts", 6), "1000");
    EXPECT_EQ(after(equity, "currency", 6), "USDT");
    EXPECT_EQ(after(equity, "unrealized_pnl", 6), "0.0200");
    EXPECT_EQ(after(equity, "commissions", 6), "0.00000010");
    EXPECT_EQ(after(equity, "pnl", 6), "0.01999990");
    EXPECT_EQ(after(equity, "unmarked", 6), "0");

    // And again the next interval, at the new price.
    quote(669900, 669905);
    advance(EVERY);
    const auto later = wait_for("HSET", 2);
    ASSERT_EQ(later.size(), 2u);
    EXPECT_EQ(after(later[1].args, "unrealized_pnl", 2), "-0.0200");
    EXPECT_TRUE(poll_until([&] { return published.stats().sent == 3; }));
}

TEST_F(RedisPublisherTest, NothingIsWrittenBeforeAPositionIsKnown) {
    const auto& published = publisher();
    advance(EVERY);
    advance(EVERY);
    poll_for(100ms);
    EXPECT_EQ(published.stats().sent, 0u);
}

TEST_F(RedisPublisherTest, APositionWithoutAPriceIsLeftOutOfTheEquity) {
    static_cast<void>(publisher());
    ASSERT_TRUE(snapshot_long()); // and no market data yet
    advance(EVERY);

    const auto hsets = wait_for("HSET");
    ASSERT_EQ(hsets.size(), 1u);
    EXPECT_EQ(after(hsets[0].args, "side", 2), "long");
    EXPECT_EQ(after(hsets[0].args, "mark", 2), "");
    EXPECT_EQ(after(hsets[0].args, "unrealized_pnl", 2), "");

    const auto xadds = wait_for("XADD", "scoof:equity");
    ASSERT_EQ(xadds.size(), 1u);
    EXPECT_EQ(after(xadds[0].args, "unmarked", 6), "1");
    EXPECT_EQ(after(xadds[0].args, "unrealized_pnl", 6), "0");
}

TEST_F(RedisPublisherTest, WhatWouldWaitPastMaxPendingIsDropped) {
    mode = Mode::hang;
    const auto& published = publisher({.every = EVERY, .max_pending = 1});
    buy("o-1", 1, 670000);
    buy("o-2", 1, 670000);
    buy("o-3", 1, 670000);

    EXPECT_EQ(published.stats().sent, 1u);
    EXPECT_EQ(published.stats().dropped, 2u);
    // Told once, for both.
    EXPECT_EQ(reporter.lines(ReportLevel::error).size(), 1u);
    EXPECT_TRUE(reporter.said(ReportLevel::error, "dropping"));
}

TEST_F(RedisPublisherTest, SendingAgainAfterDroppingIsSaid) {
    mode = Mode::answer;
    const auto& published = publisher({.every = EVERY, .max_pending = 1});
    buy("o-1", 1, 670000);
    buy("o-2", 1, 670000); // the first is not answered yet
    EXPECT_EQ(published.stats().dropped, 1u);
    ASSERT_EQ(wait_for("XADD").size(), 1u);
    poll_for(50ms); // for the first's answer to come back
    buy("o-3", 1, 670000);
    EXPECT_EQ(published.stats().sent, 2u);
    EXPECT_TRUE(reporter.said(ReportLevel::info, "sending again, 1 requests dropped so far"));
}

TEST_F(RedisPublisherTest, AFailureIsToldOnceUntilPublishingWorksAgain) {
    mode = Mode::refuse;
    const auto& published = publisher();
    buy("o-1", 1, 670000);
    buy("o-2", 1, 670000);
    ASSERT_TRUE(poll_until([&] { return published.stats().failed == 2; }));
    EXPECT_EQ(reporter.lines(ReportLevel::error).size(), 1u);
    EXPECT_TRUE(reporter.said(ReportLevel::error, "WRONGTYPE"));

    mode = Mode::answer;
    buy("o-3", 1, 670000);
    ASSERT_TRUE(poll_until([&] { return reporter.said(ReportLevel::info, "publishing again"); }));
    EXPECT_EQ(published.stats().failed, 2u);
}

TEST_F(RedisPublisherTest, ThePublisherMayGoBeforeItsRequestsAreAnswered) {
    mode = Mode::refuse;
    static_cast<void>(publisher());
    buy("o-1", 1, 670000);
    drop_publisher();
    // The refusal comes after: its handler runs, and tells no one.
    ASSERT_EQ(wait_for("XADD").size(), 1u);
    poll_for(50ms);
    EXPECT_TRUE(reporter.lines().empty());
}

TEST_F(RedisPublisherTest, TheAddonPublishesThroughAClientOfItsOwn) {
    auto added = addon("addon");
    ASSERT_NE(added, nullptr);
    EXPECT_TRUE(reporter.said(ReportLevel::info, "under addon:"));
    buy("o-1", 1, 670000);

    // Both the test's client and the addon's are connected, but only the addon publishes.
    const auto xadds = wait_for("XADD");
    ASSERT_EQ(xadds.size(), 1u);
    EXPECT_EQ(xadds[0].args[1], "addon:fills");
    added.reset();
}

TEST_F(RedisPublisherTest, WhatAStrategyShowsIsWrittenTheLatestOnceEachInterval) {
    static_cast<void>(publisher());
    show("ema", "fast", 1.5);
    show("ema", "fast", 1.75); // the same name again before the write: only the latest is written
    show("ema", "long", true);
    show("ema", "state", std::string_view("waiting"));
    advance(EVERY);

    // Written though no position is known.
    const auto hsets = wait_for("HSET");
    ASSERT_EQ(hsets.size(), 1u);
    const auto& hash = hsets[0].args;
    EXPECT_EQ(hash[1], "scoof:strategy:ema");
    EXPECT_EQ(hash.size(), 2u + 2 * 3); // HSET, the key, and three names with their values
    EXPECT_EQ(after(hash, "fast", 2), "1.75");
    EXPECT_EQ(after(hash, "long", 2), "1");
    EXPECT_EQ(after(hash, "state", 2), "waiting");

    const auto xadds = wait_for("XADD", "scoof:strategy:ema:values");
    ASSERT_EQ(xadds.size(), 1u);
    EXPECT_EQ(after(xadds[0].args, "ts", 6), "1000");
    EXPECT_EQ(after(xadds[0].args, "fast", 6), "1.75");

    const auto sadds = wait_for("SADD");
    ASSERT_EQ(sadds.size(), 1u);
    EXPECT_EQ(sadds[0].args, (std::vector<std::string>{"SADD", "scoof:strategies", "ema"}));

    // Next time, only what changed: the same value shown again is no change.
    show("ema", "fast", 1.75);
    show("ema", "state", std::string_view("in"));
    advance(EVERY);
    const auto later = wait_for("HSET", 2);
    ASSERT_EQ(later.size(), 2u);
    EXPECT_EQ(later[1].args, (std::vector<std::string>{"HSET", "scoof:strategy:ema", "state", "in"}));

    // And nothing when nothing changed.
    advance(EVERY);
    poll_for(50ms);
    EXPECT_EQ(wait_for("HSET", 2).size(), 2u); // the two before, and no third
}

TEST_F(RedisPublisherTest, AnIntervalsTradesAreABarAndItsLastQuoteAQuote) {
    static_cast<void>(publisher());
    trade(670000, 1000, 100ms);
    trade(670050, 2000, 200ms);
    trade(669980, 500, 300ms);
    quote(669990, 670000);
    quote(669995, 670000); // the last of the interval is the one written
    advance(EVERY);

    const std::string bars_key = std::string("scoof:bars:") + std::string(BTC);
    const auto bars = wait_for("XADD", bars_key);
    ASSERT_EQ(bars.size(), 1u);
    const auto& bar = bars[0].args;
    EXPECT_EQ(after(bar, "bar_type", 6), std::string(BTC) + "-1-SECOND-LAST-INTERNAL");
    EXPECT_EQ(after(bar, "open", 6), "67000.0");
    EXPECT_EQ(after(bar, "high", 6), "67005.0");
    EXPECT_EQ(after(bar, "low", 6), "66998.0");
    EXPECT_EQ(after(bar, "close", 6), "66998.0");
    EXPECT_EQ(after(bar, "volume", 6), "3.500");
    EXPECT_EQ(after(bar, "ts_venue", 6), "1000"); // when it closed

    const std::string quotes_key = std::string("scoof:quotes:") + std::string(BTC);
    const auto quotes = wait_for("XADD", quotes_key);
    ASSERT_EQ(quotes.size(), 1u);
    EXPECT_EQ(after(quotes[0].args, "bid", 6), "66999.5");
    EXPECT_EQ(after(quotes[0].args, "ask", 6), "67000.0");
    EXPECT_EQ(after(quotes[0].args, "instrument", 6), BTC);

    const auto sadds = wait_for("SADD", "scoof:instruments");
    ASSERT_EQ(sadds.size(), 1u);
    EXPECT_EQ(sadds[0].args[2], BTC);

    // A quote alone makes no bar; then nothing, and nothing is written.
    quote(670010, 670020);
    advance(EVERY);
    EXPECT_EQ(wait_for("XADD", quotes_key, 2).size(), 2u);
    advance(EVERY);
    poll_for(50ms);
    EXPECT_EQ(wait_for("XADD", bars_key).size(), 1u);
    EXPECT_EQ(wait_for("XADD", quotes_key, 2).size(), 2u);
}

TEST_F(RedisPublisherTest, BarsAreOfTheInterval) {
    static_cast<void>(publisher({.every = 250ms}));
    trade(670000, 1000, 100ms);
    advance(250ms);
    const auto bars = wait_for("XADD", std::string("scoof:bars:") + std::string(BTC));
    ASSERT_EQ(bars.size(), 1u);
    EXPECT_EQ(after(bars[0].args, "bar_type", 6), std::string(BTC) + "-250-MILLISECOND-LAST-INTERNAL");
}

TEST_F(RedisPublisherTest, APositionsHistoryHasAnEntryEachIntervalItIsOpenOrMoved) {
    static_cast<void>(publisher());
    buy("o-1", 2, 670000);
    quote(670100, 670105);
    advance(EVERY);
    const std::string history = std::string("scoof:position:") + std::string(BTC) + ":history";
    const auto first = wait_for("XADD", history);
    ASSERT_EQ(first.size(), 1u);
    EXPECT_EQ(after(first[0].args, "ts", 6), "1000");
    EXPECT_EQ(after(first[0].args, "side", 6), "long");
    EXPECT_EQ(after(first[0].args, "quantity", 6), "0.002");
    EXPECT_EQ(after(first[0].args, "unrealized_pnl", 6), "0.0200");

    // Open, so again the next interval.
    advance(EVERY);
    EXPECT_EQ(wait_for("XADD", history, 2).size(), 2u);
}

TEST_F(RedisPublisherTest, AFlatPositionUnmovedHasNoMoreHistory) {
    static_cast<void>(publisher());
    ASSERT_TRUE(snapshot_flat()); // known, and flat
    advance(EVERY);
    const std::string history = std::string("scoof:position:") + std::string(BTC) + ":history";
    ASSERT_EQ(wait_for("XADD", history).size(), 1u); // it moved: from nothing
    EXPECT_EQ(after(wait_for("XADD", history)[0].args, "side", 6), "flat");
    advance(EVERY);
    poll_for(50ms);
    EXPECT_EQ(wait_for("XADD", history, 2).size(), 1u);
}

TEST_F(RedisPublisherTest, TheAddonWritesWhatTheRunIs) {
    auto added = addon("bot");
    const auto meta = wait_for("HSET", "bot:meta");
    ASSERT_EQ(meta.size(), 1u);
    EXPECT_EQ(after(meta[0].args, "strategy", 2), "ema");
    EXPECT_EQ(after(meta[0].args, "instruments", 2), BTC);
    EXPECT_EQ(after(meta[0].args, "venue", 2), "bybit");
    EXPECT_EQ(after(meta[0].args, "environment", 2), "demo");
    EXPECT_EQ(after(meta[0].args, "started", 2), "1700000000000");

    // Again each minute, as Redis may have started over meanwhile.
    advance(EVERY);
    poll_for(50ms);
    EXPECT_EQ(wait_for("HSET", "bot:meta").size(), 1u);
    advance(60s);
    EXPECT_EQ(wait_for("HSET", "bot:meta", 2).size(), 2u);
    added.reset();
}
