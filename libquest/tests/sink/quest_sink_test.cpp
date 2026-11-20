// Tests for QuestSink and TableSetup against a local server that answers as QuestDB does: when
// lines go, and what is told when QuestDB is not there or refuses.

#include <chrono>
#include <memory>
#include <stdexcept>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

#include <gtest/gtest.h>

#include "connect/https/HttpsClient.h"
#include "connect/io/IOContext.h"
#include "model/book/BookSide.h"
#include "model/book/OrderBookDelta.h"
#include "model/book/OrderBookDeltas.h"
#include "model/domain/InstrumentId.h"
#include "model/domain/Price.h"
#include "model/domain/Quantity.h"
#include "model/tick/AggressorSide.h"
#include "model/tick/TradeTick.h"
#include "output/report/RecordingReporter.h"
#include "quest/sink/QuestSink.h"
#include "quest/sink/TableSetup.h"
#include "quest/table/QuestTables.h"
#include "support/QuestTestServer.h"

namespace {
    using namespace std::chrono_literals;
    using namespace scoof;
    using output::RecordingReporter;
    using output::ReportLevel;
    using quest::QuestSink;
    using quest::QuestSinkConfig;
    using quest::test::QuestTestServer;

    const InstrumentId BTC = *InstrumentId::from("BTCUSDT-LINEAR.BYBIT"); // prices at 0.1, sizes at 0.001

    TradeTick trade(const std::int64_t price) {
        return *TradeTick::from(BTC, Price(price, 1), Quantity(1, 3), AggressorSide::Buyer, "t-1", 5ms, 6ms);
    }

    class QuestSinkTest: public ::testing::Test {
    protected:
        std::unique_ptr<QuestSink> make(QuestSinkConfig config = {}) {
            auto sink = QuestSink::create(context, {.host = "localhost", .port = quest.port()}, {.retry_timeout = 0ms}, reporter, std::move(config));
            if (!sink) {
                throw std::system_error(sink.error());
            }
            return std::move(*sink);
        }

        // Runs the home loop until the sink's tables are made.
        void until_ready(const QuestSink& sink) {
            const auto end = std::chrono::steady_clock::now() + 5s;
            while (!sink.ready() && std::chrono::steady_clock::now() < end) {
                if (context.poll() == 0) {
                    std::this_thread::sleep_for(1ms);
                }
            }
            ASSERT_TRUE(sink.ready()) << "the tables were not made";
        }

        QuestTestServer quest;
        RecordingReporter reporter;
        io::IOContext context;
    };
}

TEST_F(QuestSinkTest, LinesGoOnceTheTablesAreMade) {
    const auto sink = make();
    sink->write("trades", trade(670000));
    ASSERT_TRUE(sink->flush_and_wait(5s));
    EXPECT_EQ(quest.lines(), "");

    sink->make_tables({"CREATE A;", "CREATE B;"});
    until_ready(*sink);
    ASSERT_TRUE(sink->flush_and_wait(5s));
    EXPECT_TRUE(quest.lines().starts_with("trades,instrument=BTCUSDT-LINEAR.BYBIT,aggressor=buyer ")) << quest.lines();
    EXPECT_EQ(quest.statements(), (std::vector<std::string>{"CREATE%20A%3B", "CREATE%20B%3B"}));
    EXPECT_EQ(sink->stats().rows_written, 1u);
    EXPECT_EQ(sink->client_stats().rows_sent, 1u);
}

TEST_F(QuestSinkTest, TheFlushTimerHandsTheLinesOn) {
    const auto sink = make({.flush_every = 20ms});
    sink->make_tables({"CREATE A;"});
    until_ready(*sink);
    sink->write("trades", trade(670000));
    const auto end = std::chrono::steady_clock::now() + 5s;
    while (quest.lines().empty() && std::chrono::steady_clock::now() < end) {
        if (context.poll() == 0) {
            std::this_thread::sleep_for(1ms);
        }
    }
    EXPECT_FALSE(quest.lines().empty());
}

TEST_F(QuestSinkTest, TablesArePrefixed) {
    const auto sink = make({.table_prefix = "demo_"});
    EXPECT_EQ(sink->table("trades"), "demo_trades");
}

TEST_F(QuestSinkTest, BooksAreWrittenOfTheirDepthFromTheirFirstSnapshot) {
    const auto sink = make({.book_depth = 1});
    sink->make_tables({"CREATE A;"});
    until_ready(*sink);
    const auto update = [](const bool snapshot, const std::uint64_t sequence) {
        return *OrderBookDeltas::from(BTC, 1, 3,
                                      {OrderBookDelta::update(BookSide::Bid, Price(670000, 1), Quantity(1, 3)),
                                       OrderBookDelta::update(BookSide::Bid, Price(669990, 1), Quantity(1, 3))},
                                      snapshot, sequence, 5ms, 5ms);
    };
    sink->write_book("books", update(false, 1));
    sink->write_book("books", update(true, 2));
    sink->write_book("books", update(false, 1)); // stale: waits for a snapshot
    sink->write_book("books", update(false, 3));
    ASSERT_TRUE(sink->flush_and_wait(5s));
    EXPECT_EQ(QuestTestServer::count_of(quest.lines(), "books,instrument=BTCUSDT-LINEAR.BYBIT bids=="), 1u) << quest.lines();
    EXPECT_EQ(sink->stats().books_refused, 1u);
}

TEST_F(QuestSinkTest, NoBooksAreWrittenOfNoDepth) {
    const auto sink = make({.book_depth = 0});
    sink->make_tables({"CREATE A;"});
    until_ready(*sink);
    sink->write_book("books", *OrderBookDeltas::from(BTC, 1, 3, {OrderBookDelta::update(BookSide::Bid, Price(670000, 1), Quantity(1, 3))}, true, 1, 5ms, 5ms));
    ASSERT_TRUE(sink->flush_and_wait(5s));
    EXPECT_EQ(quest.lines(), "");
}

TEST_F(QuestSinkTest, LostBatchesAreToldOnceUntilLinesAreTakenAgain) {
    const auto sink = make();
    sink->make_tables({"CREATE A;"});
    until_ready(*sink);
    quest.refusing = true;
    sink->write("trades", trade(670000));
    ASSERT_TRUE(sink->flush_and_wait(5s));
    sink->write("trades", trade(670001));
    ASSERT_TRUE(sink->flush_and_wait(5s));
    ASSERT_EQ(reporter.lines(ReportLevel::error).size(), 1u);
    EXPECT_NE(reporter.lines(ReportLevel::error)[0].find("the server refused the lines: bad line"), std::string::npos) << reporter.lines(ReportLevel::error)[0];

    quest.refusing = false;
    sink->write("trades", trade(670002));
    ASSERT_TRUE(sink->flush_and_wait(5s));
    sink->flush();
    EXPECT_EQ(reporter.lines(ReportLevel::error).size(), 1u);
    EXPECT_EQ(reporter.lines(ReportLevel::info).back(), "questdb: lines taken again");
}

TEST_F(QuestSinkTest, LinesBeyondTheLargestBufferAreDroppedWhileTheTablesAreNotMade) {
    const auto sink = make({.max_buffer_bytes = 100});
    for (int i = 0; i < 10; ++i) {
        sink->write("trades", trade(670000 + i));
    }
    EXPECT_GT(sink->stats().rows_dropped, 0u);
    ASSERT_EQ(reporter.lines(ReportLevel::error).size(), 1u);
    EXPECT_EQ(reporter.lines(ReportLevel::error)[0], "questdb: the tables are not made yet; dropping lines meanwhile");
}

TEST_F(QuestSinkTest, ARefusedLineIsToldOnceAndCounted) {
    const auto sink = make();
    sink->write("bad/name", trade(670000));
    sink->write("bad/name", trade(670001));
    EXPECT_EQ(sink->stats().rows_refused, 2u);
    ASSERT_EQ(reporter.lines(ReportLevel::error).size(), 1u);
    EXPECT_NE(reporter.lines(ReportLevel::error)[0].find("invalid table name: bad/name"), std::string::npos);
}

TEST_F(QuestSinkTest, CloseSendsWhatIsLeftAndTakesNoMore) {
    const auto sink = make({.flush_every = 0ms});
    sink->make_tables({"CREATE A;"});
    until_ready(*sink);
    sink->write("trades", trade(670000));
    sink->close();
    EXPECT_EQ(QuestTestServer::count_of(quest.lines(), "trades,"), 1u);
    sink->write("trades", trade(670001));
    sink->flush(); // closed: nothing goes, and nothing fails
    EXPECT_FALSE(sink->flush_and_wait(10ms));
    EXPECT_TRUE(reporter.lines(ReportLevel::error).empty());
}

TEST_F(QuestSinkTest, ClosingBeforeTheTablesAreMadeSaysWhatIsLost) {
    quest.refusing_exec = true;
    const auto sink = make();
    sink->make_tables({"CREATE A;"});
    sink->write("trades", trade(670000));
    sink->close();
    const auto errors = reporter.lines(ReportLevel::error);
    ASSERT_FALSE(errors.empty());
    EXPECT_EQ(errors.back(), "questdb: stopped before the tables were made; 1 lines not written");
}

TEST(TableSetupTest, QueriesAreUrlEncoded) {
    EXPECT_EQ(quest::url_encoded(R"(CREATE TABLE "a b" (x LONG);)"), "CREATE%20TABLE%20%22a%20b%22%20%28x%20LONG%29%3B");
    EXPECT_EQ(quest::url_encoded("ok-_.~09AZaz"), "ok-_.~09AZaz");
    EXPECT_EQ(quest::url_encoded("ü"), "%C3%BC");
}

TEST(TableSetupTest, MakesEachTableThenSaysItIsReady) {
    QuestTestServer quest;
    const io::IOContext context;
    RecordingReporter reporter;
    auto client = https::HttpsClient::create(context, {.host = "localhost", .port = quest.port()}, {.tls = false});
    ASSERT_TRUE(client);
    bool ready = false;
    const quest::TableSetup setup(context, std::move(*client), "Bearer secret", {"CREATE A;", "CREATE B;"}, reporter, 50ms, [&] {
        ready = true;
        context.stop();
    });
    const auto stop = context.after(5s, [&] { context.stop(); });
    context.run();

    EXPECT_TRUE(ready);
    EXPECT_TRUE(setup.done());
    EXPECT_EQ(quest.statements(), (std::vector<std::string>{"CREATE%20A%3B", "CREATE%20B%3B"}));
    for (const auto& request: quest.received()) {
        EXPECT_EQ(request.header("Authorization"), "Bearer secret");
    }
}

TEST(TableSetupTest, ATableRefusedIsToldOnceAndTriedAgain) {
    QuestTestServer quest;
    quest.refusing_exec = true;
    const io::IOContext context;
    RecordingReporter reporter;
    auto client = https::HttpsClient::create(context, {.host = "localhost", .port = quest.port()}, {.tls = false});
    ASSERT_TRUE(client);
    bool ready = false;
    const quest::TableSetup setup(context, std::move(*client), "", {"CREATE A;"}, reporter, 20ms, [&] {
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
