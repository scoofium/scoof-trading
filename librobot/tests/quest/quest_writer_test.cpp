// Tests for QuestWriter, TableSetup and the addon, against a local server that answers as
// QuestDB does: what the robot writes of the market, its orders and positions, when, and what it
// says when QuestDB is not there or refuses.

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

#include "HttpTestServer.h"
#include "connect/https/HttpsClient.h"
#include "connect/ilp/IlpClient.h"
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
#include "robot/quest/IlpFailures.h"
#include "robot/quest/QuestAddon.h"
#include "robot/quest/QuestWriter.h"
#include "robot/quest/TableSetup.h"
#include "robot/setup/RobotRun.h"
#include "robot/setup/TradingPlan.h"

namespace {
    using namespace std::chrono_literals;
    using namespace scoof;
    using output::RecordingReporter;
    using output::ReportLevel;
    using robot::IlpFailures;
    using robot::QuestWriter;
    using robot::QuestWriterConfig;
    using Node = robot::Node;
    using test::HttpReceived;
    using test::HttpTestServer;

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

    // QuestDB as the tests need it: its settings, its /exec, and its /write, which takes what
    // it is sent, or refuses it while `refusing`.
    class Quest final {
    public:
        Quest():
            server([this](const HttpReceived& request) -> HttpTestServer::Reply {
                if (request.target == "/settings") {
                    return HttpTestServer::Respond{.body = R"({"config":{"line.proto.support.versions":[1,2,3]}})"};
                }
                if (request.target.starts_with("/exec")) {
                    if (refusing_exec.load()) {
                        return HttpTestServer::Respond{.status = 400, .body = R"({"error":"no"})"};
                    }
                    return HttpTestServer::Respond{.body = R"({"ddl":"OK"})"};
                }
                if (refusing.load()) {
                    return HttpTestServer::Respond{.status = 400, .body = R"({"message":"bad line","line":1})", .headers = {{"Content-Type", "application/json"}}};
                }
                return HttpTestServer::Respond{.status = 204};
            }) {}

        // The lines written so far, every body of /write one after the other.
        [[nodiscard]]
        std::string lines() const {
            std::string all;
            for (const auto& request: server.received()) {
                if (request.target.starts_with("/write") && !refusing.load()) {
                    all += request.body;
                }
            }
            return all;
        }

        [[nodiscard]]
        std::vector<std::string> statements() const {
            std::vector<std::string> made;
            for (const auto& request: server.received()) {
                if (request.target.starts_with("/exec?query=")) {
                    made.push_back(request.target.substr(std::string_view("/exec?query=").size()));
                }
            }
            return made;
        }

        std::atomic<bool> refusing{false};
        std::atomic<bool> refusing_exec{false};
        HttpTestServer server;
    };

    // How many times `text` holds `part`.
    std::size_t count_of(const std::string_view text, const std::string_view part) {
        std::size_t count = 0;
        for (auto at = text.find(part); at != std::string_view::npos; at = text.find(part, at + part.size())) {
            ++count;
        }
        return count;
    }

    class QuestWriterTest: public ::testing::Test {
    protected:
        QuestWriterTest():
            _client(make_client()),
            _node(_clock, {}, instruments()) {
            if (!_node.execution().register_client(std::make_unique<SilentClient>()) || !_node.execution().start()) {
                throw std::logic_error("the execution engine would not start");
            }
        }

        ilp::IlpClient make_client() {
            auto client = ilp::IlpClient::create(_context, {.host = "localhost", .port = quest.server.port()},
                                                 {.retry_timeout = 0ms, .on_failure = [this](const ilp::IlpFailure& failure) { failures.add(failure); }});
            if (!client) {
                throw std::system_error(client.error());
            }
            return std::move(*client);
        }

        QuestWriter& writer(QuestWriterConfig config = {}) {
            _writer = std::make_unique<QuestWriter>(_node, _client, failures, reporter, std::move(config));
            return *_writer;
        }

        // Runs the client's loop until everything handed to it is done with.
        void drain() {
            bool done = false;
            _client.flush([&] { done = true; });
            const auto end = std::chrono::steady_clock::now() + 5s;
            while (!done && std::chrono::steady_clock::now() < end) {
                if (_context.poll() == 0) {
                    std::this_thread::sleep_for(1ms);
                }
            }
            ASSERT_TRUE(done) << "the client did not finish sending";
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

        Quest quest;
        IlpFailures failures;
        RecordingReporter reporter;

    private:
        io::IOContext _context; // before the client, which runs on it
        ilp::IlpClient _client;
        ManualClock _clock;
        Node _node;
        std::unique_ptr<QuestWriter> _writer; // last, as it listens to the node
    };
}

TEST_F(QuestWriterTest, NothingGoesBeforeTheTablesAreMade) {
    auto& quest_writer = writer();
    trade(670000);
    advance(1s);
    drain();
    EXPECT_EQ(quest.lines(), "");

    quest_writer.tables_ready();
    drain();
    EXPECT_TRUE(quest.lines().starts_with("trades,instrument=BTCUSDT-LINEAR.BYBIT,aggressor=buyer ")) << quest.lines();
    EXPECT_EQ(quest_writer.stats().rows_written, 1u);
}

TEST_F(QuestWriterTest, TheMarketTheStrategiesTakeIsWrittenAsItComes) {
    auto& quest_writer = writer();
    quest_writer.tables_ready();
    trade(670000);
    quote(669990, 670010);
    advance(250ms); // the next flush
    drain();

    const auto lines = quest.lines();
    EXPECT_EQ(count_of(lines, "trades,"), 1u) << lines;
    EXPECT_EQ(count_of(lines, "quotes,"), 1u) << lines;
}

TEST_F(QuestWriterTest, ABookIsWrittenFromItsFirstSnapshot) {
    auto& quest_writer = writer({.book_depth = 2});
    quest_writer.tables_ready();
    book({OrderBookDelta::update(BookSide::Bid, Price(670000, 1), Quantity(1, 3))}, false, 1);
    book({OrderBookDelta::update(BookSide::Bid, Price(670000, 1), Quantity(1, 3)), OrderBookDelta::update(BookSide::Ask, Price(670010, 1), Quantity(2, 3))}, true, 2);
    // Stale: the book waits for the next snapshot.
    book({OrderBookDelta::update(BookSide::Bid, Price(670005, 1), Quantity(1, 3))}, false, 1);
    book({OrderBookDelta::update(BookSide::Bid, Price(670005, 1), Quantity(1, 3))}, false, 3);
    quest_writer.flush();
    drain();

    EXPECT_EQ(count_of(quest.lines(), "books,instrument=BTCUSDT-LINEAR.BYBIT bids=="), 1u) << quest.lines();
    EXPECT_EQ(quest_writer.stats().books_refused, 1u);
}

TEST_F(QuestWriterTest, NoBooksAreWrittenOfNoDepth) {
    auto& quest_writer = writer({.book_depth = 0});
    quest_writer.tables_ready();
    book({OrderBookDelta::update(BookSide::Bid, Price(670000, 1), Quantity(1, 3))}, true, 1);
    quest_writer.flush();
    drain();
    EXPECT_EQ(quest.lines(), "");
    for (const auto& statement: quest_writer.create_tables()) {
        EXPECT_EQ(statement.find("books"), std::string::npos) << statement;
    }
}

TEST_F(QuestWriterTest, EachEventOfAnOrderWritesItAndAFillItsPosition) {
    auto& quest_writer = writer();
    quest_writer.tables_ready();
    quote(670100, 670200);
    buy("o-1", 2, 670000);
    quest_writer.flush();
    drain();

    const auto lines = quest.lines();
    // Submitted, accepted, filled.
    EXPECT_EQ(count_of(lines, "orders,instrument=BTCUSDT-LINEAR.BYBIT,side=buy,type=market"), 3u) << lines;
    EXPECT_EQ(count_of(lines, "status=filled "), 1u) << lines;
    EXPECT_EQ(count_of(lines, "fills,instrument=BTCUSDT-LINEAR.BYBIT"), 1u) << lines;
    EXPECT_EQ(count_of(lines, "positions,instrument=BTCUSDT-LINEAR.BYBIT,side=long "), 1u) << lines;
}

TEST_F(QuestWriterTest, PositionsAreWrittenAgainEveryWhile) {
    auto& quest_writer = writer({.positions_every = 5s});
    quest_writer.tables_ready();
    buy("o-1", 2, 670000);
    advance(5s);
    advance(5s);
    quest_writer.flush();
    drain();
    EXPECT_EQ(count_of(quest.lines(), "positions,"), 3u) << quest.lines();
}

TEST_F(QuestWriterTest, FinishWritesThePositionsOnceMore) {
    auto& quest_writer = writer({.positions_every = 0ms});
    quest_writer.tables_ready();
    buy("o-1", 2, 670000);
    quest_writer.finish();
    drain();
    EXPECT_EQ(count_of(quest.lines(), "positions,"), 2u) << quest.lines();
}

TEST_F(QuestWriterTest, TheTablesArePrefixed) {
    auto& quest_writer = writer({.table_prefix = "demo_"});
    quest_writer.tables_ready();
    trade(670000);
    quest_writer.flush();
    drain();
    EXPECT_TRUE(quest.lines().starts_with("demo_trades,")) << quest.lines();
    const auto statements = quest_writer.create_tables();
    ASSERT_EQ(statements.size(), 9u);
    for (const auto& statement: statements) {
        EXPECT_TRUE(statement.starts_with(R"(CREATE TABLE IF NOT EXISTS "demo_)")) << statement;
    }
}

TEST_F(QuestWriterTest, LostBatchesAreToldOnceUntilLinesAreTakenAgain) {
    auto& quest_writer = writer();
    quest_writer.tables_ready();
    quest.refusing = true;
    trade(670000);
    quest_writer.flush();
    drain();
    trade(670001);
    quest_writer.flush();
    drain();
    quest_writer.flush(); // reports what the second batch's failure was
    ASSERT_EQ(reporter.lines(ReportLevel::error).size(), 1u);
    EXPECT_NE(reporter.lines(ReportLevel::error)[0].find("the server refused the lines: bad line"), std::string::npos) << reporter.lines(ReportLevel::error)[0];

    quest.refusing = false;
    trade(670002);
    quest_writer.flush();
    drain();
    quest_writer.flush();
    EXPECT_EQ(reporter.lines(ReportLevel::error).size(), 1u);
    const auto infos = reporter.lines(ReportLevel::info);
    ASSERT_FALSE(infos.empty());
    EXPECT_EQ(infos.back(), "questdb: lines taken again");
}

TEST_F(QuestWriterTest, LinesBeyondTheLargestBufferAreDroppedWhileTheTablesAreNotMade) {
    auto& quest_writer = writer({.max_buffer_bytes = 100});
    for (int i = 0; i < 10; ++i) {
        trade(670000 + i);
    }
    EXPECT_GT(quest_writer.stats().rows_dropped, 0u);
    ASSERT_EQ(reporter.lines(ReportLevel::error).size(), 1u);
    EXPECT_EQ(reporter.lines(ReportLevel::error)[0], "questdb: the tables are not made yet; dropping lines meanwhile");
}

TEST(TableSetupTest, QueriesAreUrlEncoded) {
    EXPECT_EQ(robot::url_encoded(R"(CREATE TABLE "a b" (x LONG);)"), "CREATE%20TABLE%20%22a%20b%22%20%28x%20LONG%29%3B");
    EXPECT_EQ(robot::url_encoded("ok-_.~09AZaz"), "ok-_.~09AZaz");
    EXPECT_EQ(robot::url_encoded("ü"), "%C3%BC");
}

TEST(TableSetupTest, MakesEachTableThenSaysItIsReady) {
    Quest quest;
    const io::IOContext context;
    RecordingReporter reporter;
    auto client = https::HttpsClient::create(context, {.host = "localhost", .port = quest.server.port()}, {.tls = false});
    ASSERT_TRUE(client);
    bool ready = false;
    const robot::TableSetup setup(context, std::move(*client), "Bearer secret", {"CREATE A;", "CREATE B;"}, reporter, 50ms, [&] {
        ready = true;
        context.stop();
    });
    const auto stop = context.after(5s, [&] { context.stop(); });
    context.run();

    EXPECT_TRUE(ready);
    EXPECT_TRUE(setup.done());
    EXPECT_EQ(quest.statements(), (std::vector<std::string>{"CREATE%20A%3B", "CREATE%20B%3B"}));
    for (const auto& request: quest.server.received()) {
        EXPECT_EQ(request.header("Authorization"), "Bearer secret");
    }
}

TEST(TableSetupTest, ATableRefusedIsToldOnceAndTriedAgain) {
    Quest quest;
    quest.refusing_exec = true;
    const io::IOContext context;
    RecordingReporter reporter;
    auto client = https::HttpsClient::create(context, {.host = "localhost", .port = quest.server.port()}, {.tls = false});
    ASSERT_TRUE(client);
    bool ready = false;
    const robot::TableSetup setup(context, std::move(*client), "", {"CREATE A;"}, reporter, 20ms, [&] {
        ready = true;
        context.stop();
    });
    const auto heal = context.after(150ms, [&] { quest.refusing_exec = false; });
    const auto stop = context.after(5s, [&] { context.stop(); });
    context.run();

    EXPECT_TRUE(ready);
    EXPECT_GT(quest.statements().size(), 2u);
    ASSERT_EQ(reporter.lines(ReportLevel::error).size(), 1u);
    EXPECT_NE(reporter.lines(ReportLevel::error)[0].find(R"(400 {"error":"no"})"), std::string::npos) << reporter.lines(ReportLevel::error)[0];
    EXPECT_EQ(reporter.lines(ReportLevel::info).back(), "questdb: tables made");
}

TEST_F(QuestWriterTest, TheAddonMakesTheTablesThenWritesUntilItIsDestroyed) {
    const auto factory = robot::quest_addon(context(), {.host = "localhost", .port = quest.server.port()}, {}, {.table_prefix = "t_"});
    const robot::TradingPlan plan{};
    const robot::RobotRun run{.plan = plan, .venue = "bybit", .environment = "demo"};
    auto addon = factory(node(), run, reporter);
    ASSERT_NE(addon, nullptr);

    // The tables are made on the node's loop, this test's.
    const auto end = std::chrono::steady_clock::now() + 5s;
    while (quest.statements().size() < 9 && std::chrono::steady_clock::now() < end) {
        if (context().poll() == 0) {
            std::this_thread::sleep_for(1ms);
        }
    }
    ASSERT_EQ(quest.statements().size(), 9u);
    for (int i = 0; i < 10 && context().poll() > 0; ++i) {
    }

    trade(670000);
    buy("o-1", 2, 670000);
    addon.reset(); // writes the positions once more, and waits for the lines to go

    const auto lines = quest.lines();
    EXPECT_EQ(count_of(lines, "t_trades,"), 1u) << lines;
    EXPECT_EQ(count_of(lines, "t_orders,"), 3u) << lines;
    EXPECT_EQ(count_of(lines, "t_positions,"), 2u) << lines;
    EXPECT_TRUE(reporter.lines(ReportLevel::error).empty());
}
