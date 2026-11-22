// Tests for TsdbWriter and the addon, against a local server that answers as QuestDB does:
// what the robot writes of the market, its orders and positions, and when. libtsdb's tests test
// the sink it writes through.

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include "connect/io/IOContext.h"
#include "engine/execution/ExecutionClient.h"
#include "engine/time/ManualClock.h"
#include "model/book/BookSide.h"
#include "model/book/OrderBookDelta.h"
#include "model/book/OrderBookDeltas.h"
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
#include "model/tick/AggressorSide.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"
#include "output/report/RecordingReporter.h"
#include "robot/Robot.h"
#include "robot/setup/RobotRun.h"
#include "robot/setup/TradingPlan.h"
#include "robot/tsdb/TsdbAddon.h"
#include "robot/tsdb/TsdbWriter.h"
#include "tsdb/questdb/QuestDb.h"
#include "tsdb/sink/TsdbSink.h"
#include "support/QuestDbTestServer.h"

namespace {
    using namespace std::chrono_literals;
    using namespace scoof;
    using output::RecordingReporter;
    using output::ReportLevel;
    using Node = robot::Node;
    using tsdb::TsdbSink;
    using tsdb::TsdbSinkConfig;
    using tsdb::test::QuestDbTestServer;
    using robot::TsdbWriter;
    using robot::TsdbWriterConfig;

    constexpr std::string_view BTC = "BTCUSDT-LINEAR.BYBIT"; // prices at 0.1, sizes at 0.001

    const Currency& usdt() {
        static const Currency currency = *Currency::from(8, "USDT");
        return currency;
    }

    Instruments instruments() {
        Instruments out;
        const auto spec = *InstrumentSpec::from(*InstrumentId::from(BTC), Price(1, 1), Quantity(1, 3), Quantity(1, 3));
        out.add(Instrument(*CryptoPerpetual::from(spec, *Currency::from(8, "BTC"), usdt(), usdt())));
        return out;
    }

    // A venue that does nothing with what it is sent: the tests say what becomes of it.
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

    std::size_t count_of(const std::string_view text, const std::string_view part) {
        return QuestDbTestServer::count_of(text, part);
    }

    class TsdbWriterTest: public ::testing::Test {
    protected:
        TsdbWriterTest():
            _node(_clock, {}, instruments()) {
            if (!_node.execution().register_client(std::make_unique<SilentClient>()) || !_node.execution().start()) {
                throw std::logic_error("the execution engine would not start");
            }
        }

        // A writer through a sink of its own, whose tables are made before it returns.
        TsdbWriter& writer(TsdbSinkConfig sink = {}, TsdbWriterConfig config = {}) {
            sink.flush_every = 0ms; // the tests flush
            auto made = TsdbSink::create(_context, tsdb::questdb::QuestDb(), {.host = "localhost", .port = tsdb.port()}, {.retry_timeout = 0ms}, reporter, std::move(sink));
            if (!made) {
                throw std::system_error(made.error());
            }
            _sink = std::move(*made);
            _writer = std::make_unique<TsdbWriter>(_node, *_sink, config);
            const auto end = std::chrono::steady_clock::now() + 5s;
            while (!_sink->ready() && std::chrono::steady_clock::now() < end) {
                if (_context.poll() == 0) {
                    std::this_thread::sleep_for(1ms);
                }
            }
            if (!_sink->ready()) {
                throw std::runtime_error("the tables were not made");
            }
            return *_writer;
        }

        // Sends all that was written, and waits for it.
        void drain() {
            ASSERT_TRUE(_sink->flush_and_wait(5s)) << "the client did not finish sending";
        }

        void advance(const std::chrono::milliseconds by) {
            _clock.advance_by(by);
        }

        void trade(const std::int64_t price, const std::chrono::milliseconds at = 5ms) {
            ASSERT_TRUE(_node.data().process(*TradeTick::from(*InstrumentId::from(BTC), Price(price, 1), Quantity(1, 3), AggressorSide::Buyer, "t-1", at, at)));
        }

        void quote(const std::int64_t bid, const std::int64_t ask) {
            ASSERT_TRUE(_node.data().process(*QuoteTick::from(*InstrumentId::from(BTC), Price(bid, 1), Price(ask, 1), Quantity(1000, 3), Quantity(1000, 3), 5ms, 5ms)));
        }

        void book(std::vector<OrderBookDelta> deltas, const bool snapshot, const std::uint64_t sequence) {
            ASSERT_TRUE(_node.data().process(*OrderBookDeltas::from(*InstrumentId::from(BTC), 1, 3, std::move(deltas), snapshot, sequence, 5ms, 5ms)));
        }

        // An order bought at once: of `quantity` thousandths at `price` tenths.
        void buy(const std::string_view id, const std::uint64_t quantity, const std::int64_t price) {
            const InstrumentSpec& spec = spec_of(*_node.instruments().find(BTC));
            auto order = Order::from(spec, OrderParams{.client_order_id = *ClientOrderId::from(id), .side = OrderSide::Buy, .type = OrderType::Market, .quantity = Quantity(quantity, 3),
                                                      .time_in_force = TimeInForce::ImmediateOrCancel},
                                     0ms);
            ASSERT_TRUE(order);
            ASSERT_TRUE(_node.execution().submit(std::move(*order), "ema"));
            const auto venue_id = *VenueOrderId::from(std::string("v-") + std::string(id));
            ASSERT_TRUE(_node.execution().process(OrderAccepted{.client_order_id = *ClientOrderId::from(id), .venue_order_id = venue_id, .ts_venue = 1ms, .ts_local = 1ms}));
            ASSERT_TRUE(_node.execution().process(OrderFilled{.client_order_id = *ClientOrderId::from(id),
                                                              .venue_order_id = venue_id,
                                                              .instrument_id = *InstrumentId::from(BTC),
                                                              .trade_id = *TradeId::from(std::string("t-") + std::string(id)),
                                                              .side = OrderSide::Buy,
                                                              .last_quantity = Quantity(quantity, 3),
                                                              .last_price = Price(price, 1),
                                                              .commission = Money(10, 8),
                                                              .commission_currency = usdt(),
                                                              .ts_venue = 2ms,
                                                              .ts_local = 3ms}));
        }

        [[nodiscard]]
        Node& node() noexcept {
            return _node;
        }

        [[nodiscard]]
        const io::IOContext& context() const noexcept {
            return _context;
        }

        QuestDbTestServer tsdb;
        RecordingReporter reporter;

    private:
        io::IOContext _context; // before the sink, which is at home on it
        ManualClock _clock;
        Node _node;
        std::unique_ptr<TsdbSink> _sink;
        std::unique_ptr<TsdbWriter> _writer; // last, as it listens to the node and writes to the sink
    };
}

TEST_F(TsdbWriterTest, TheMarketTheStrategiesTakeIsWrittenAsItComes) {
    writer();
    trade(670000);
    quote(669990, 670010);
    drain();

    const auto lines = tsdb.lines();
    EXPECT_EQ(count_of(lines, "trades,"), 1u) << lines;
    EXPECT_EQ(count_of(lines, "quotes,"), 1u) << lines;
}

TEST_F(TsdbWriterTest, EachEventOfAnOrderWritesItAndAFillItsPosition) {
    writer();
    quote(670100, 670200);
    buy("o-1", 2, 670000);
    drain();

    const auto lines = tsdb.lines();
    // Submitted, accepted, filled.
    EXPECT_EQ(count_of(lines, "orders,instrument=BTCUSDT-LINEAR.BYBIT,side=buy,type=market"), 3u) << lines;
    EXPECT_EQ(count_of(lines, "status=filled "), 1u) << lines;
    EXPECT_EQ(count_of(lines, "fills,instrument=BTCUSDT-LINEAR.BYBIT"), 1u) << lines;
    EXPECT_EQ(count_of(lines, "positions,instrument=BTCUSDT-LINEAR.BYBIT,side=long "), 1u) << lines;
}

TEST_F(TsdbWriterTest, WithoutTheMarketOnlyTheRobotsOwnIsWritten) {
    auto& tsdb_writer = writer({}, {.market = false});
    trade(670000);
    quote(670100, 670200);
    buy("o-1", 2, 670000);
    drain();

    const auto lines = tsdb.lines();
    EXPECT_EQ(count_of(lines, "trades,"), 0u) << lines;
    EXPECT_EQ(count_of(lines, "quotes,"), 0u) << lines;
    EXPECT_EQ(count_of(lines, "orders,"), 3u) << lines;
    EXPECT_EQ(count_of(lines, "fills,"), 1u) << lines;
    // Still valued at the market, which the node keeps whether it is written or not.
    EXPECT_EQ(count_of(lines, "positions,instrument=BTCUSDT-LINEAR.BYBIT,side=long "), 1u) << lines;
    EXPECT_NE(lines.find("mark=="), std::string::npos) << lines;

    std::vector<std::string> made;
    for (const auto& table: tsdb_writer.tables()) {
        made.push_back(table.name);
    }
    EXPECT_EQ(made, (std::vector<std::string>{"fills", "orders", "positions"}));
    EXPECT_EQ(tsdb.statements().size(), 3u);
}

TEST_F(TsdbWriterTest, PositionsAreWrittenAgainEveryWhile) {
    writer({}, {.positions_every = 5s});
    buy("o-1", 2, 670000);
    advance(5s);
    advance(5s);
    drain();
    EXPECT_EQ(count_of(tsdb.lines(), "positions,"), 3u) << tsdb.lines();
}

TEST_F(TsdbWriterTest, FinishWritesThePositionsOnceMore) {
    auto& tsdb_writer = writer({}, {.positions_every = 0ms});
    buy("o-1", 2, 670000);
    tsdb_writer.finish();
    drain();
    EXPECT_EQ(count_of(tsdb.lines(), "positions,"), 2u) << tsdb.lines();
}

TEST_F(TsdbWriterTest, TheTablesArePrefixed) {
    auto& tsdb_writer = writer({.table_prefix = "demo_"});
    trade(670000);
    drain();
    EXPECT_TRUE(tsdb.lines().starts_with("demo_trades,")) << tsdb.lines();
    const auto tables = tsdb_writer.tables();
    ASSERT_EQ(tables.size(), 9u);
    for (const auto& table: tables) {
        EXPECT_TRUE(table.name.starts_with("demo_")) << table.name;
    }
}

TEST_F(TsdbWriterTest, TheAddonMakesTheTablesThenWritesUntilItIsDestroyed) {
    const auto factory =
        robot::tsdb_addon(context(), std::make_shared<const tsdb::questdb::QuestDb>(), {.host = "localhost", .port = tsdb.port()}, {}, {.table_prefix = "t_"});
    const robot::TradingPlan plan{};
    const robot::RobotRun run{.plan = plan, .venue = "bybit", .environment = "demo"};
    auto addon = factory(node(), run, reporter);
    ASSERT_NE(addon, nullptr);

    // The tables are made on the node's loop, this test's; the trade written before goes once
    // they are, and not before: its line reaching the server is what says they are made. (The
    // server having all nine statements does not: the last answer may not have come back yet.)
    trade(670000);
    const auto end = std::chrono::steady_clock::now() + 5s;
    while (tsdb.lines().empty() && std::chrono::steady_clock::now() < end) {
        if (context().poll() == 0) {
            std::this_thread::sleep_for(1ms);
        }
    }
    ASSERT_EQ(tsdb.statements().size(), 9u);
    ASSERT_FALSE(tsdb.lines().empty()) << "the tables were not made";

    buy("o-1", 2, 670000);
    addon.reset(); // writes the positions once more, and waits for the lines to go

    const auto lines = tsdb.lines();
    EXPECT_EQ(count_of(lines, "t_trades,"), 1u) << lines;
    EXPECT_EQ(count_of(lines, "t_orders,"), 3u) << lines;
    EXPECT_EQ(count_of(lines, "t_positions,"), 2u) << lines;
    EXPECT_TRUE(reporter.lines(ReportLevel::error).empty());
}
