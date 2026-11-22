// Tests for TsdbTap against a local server that answers as QuestDB does: the tables of the data
// recorded, and a line for each item handed on.

#include <chrono>
#include <memory>
#include <stdexcept>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

#include <gtest/gtest.h>

#include "adapter/common/feed/FeedData.h"
#include "collector/tsdb/TsdbTap.h"
#include "connect/io/IOContext.h"
#include "model/book/BookSide.h"
#include "model/book/OrderBookDelta.h"
#include "model/book/OrderBookDeltas.h"
#include "model/domain/Price.h"
#include "model/domain/Quantity.h"
#include "model/domain/Rate.h"
#include "model/funding/FundingRate.h"
#include "output/report/RecordingReporter.h"
#include "tsdb/questdb/QuestDb.h"
#include "tsdb/sink/TsdbSink.h"
#include "support/QuestDbTestServer.h"
#include "support/collector_test_support.h"

namespace {
    using namespace std::chrono_literals;
    using namespace scoof;
    using adapter::FeedData;
    using collector::test::SOL;
    using collector::test::trade;
    using tsdb::TsdbSink;
    using tsdb::test::QuestDbTestServer;

    class TsdbTapTest: public testing::Test {
    protected:
        TsdbSink& sink() {
            auto made = TsdbSink::create(context, tsdb::questdb::QuestDb(), {.host = "localhost", .port = tsdb.port()}, {.retry_timeout = 0ms}, reporter,
                                         {.table_prefix = "rec_", .flush_every = 0ms});
            if (!made) {
                throw std::system_error(made.error());
            }
            _sink = std::move(*made);
            return *_sink;
        }

        void until_ready() {
            const auto end = std::chrono::steady_clock::now() + 5s;
            while (!_sink->ready() && std::chrono::steady_clock::now() < end) {
                if (context.poll() == 0) {
                    std::this_thread::sleep_for(1ms);
                }
            }
            ASSERT_TRUE(_sink->ready());
        }

        QuestDbTestServer tsdb;
        output::RecordingReporter reporter;
        io::IOContext context;

    private:
        std::unique_ptr<TsdbSink> _sink;
    };
}

TEST_F(TsdbTapTest, MakesTheTablesOfTheDataRecordedAndWritesWhatItIsHanded) {
    auto& tsdb_sink = sink();
    collector::TsdbTap tap(tsdb_sink, std::vector{FeedData::Trades, FeedData::Book, FeedData::Funding});
    until_ready();

    const auto statements = tsdb.statements();
    ASSERT_EQ(statements.size(), 3u);
    EXPECT_TRUE(statements[0].starts_with("CREATE%20TABLE%20IF%20NOT%20EXISTS%20%22rec_trades%22")) << statements[0];
    EXPECT_TRUE(statements[1].starts_with("CREATE%20TABLE%20IF%20NOT%20EXISTS%20%22rec_books%22")) << statements[1];
    EXPECT_TRUE(statements[2].starts_with("CREATE%20TABLE%20IF%20NOT%20EXISTS%20%22rec_funding%22")) << statements[2];

    tap.take(trade(SOL, 150000, "t-1", 10ms));
    tap.take(*OrderBookDeltas::from(SOL, 3, 1, {OrderBookDelta::update(BookSide::Bid, Price(150000, 3), Quantity(15, 1))}, true, 1, 10ms, 11ms));
    tap.take(FundingRate(SOL, Rate(1, 4), 8h, std::nullopt, 10ms, 11ms));
    ASSERT_TRUE(tsdb_sink.flush_and_wait(5s));

    const auto lines = tsdb.lines();
    EXPECT_EQ(QuestDbTestServer::count_of(lines, "rec_trades,instrument=SOLUSDT-LINEAR.BYBIT"), 1u) << lines;
    EXPECT_EQ(QuestDbTestServer::count_of(lines, "rec_books,instrument=SOLUSDT-LINEAR.BYBIT"), 1u) << lines;
    EXPECT_EQ(QuestDbTestServer::count_of(lines, "rec_funding,instrument=SOLUSDT-LINEAR.BYBIT"), 1u) << lines;
    EXPECT_TRUE(reporter.lines(output::ReportLevel::error).empty());
}
