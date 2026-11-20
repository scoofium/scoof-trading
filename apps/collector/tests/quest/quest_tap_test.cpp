// Tests for QuestTap against a local server that answers as QuestDB does: the tables of the data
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
#include "collector/quest/QuestTap.h"
#include "connect/io/IOContext.h"
#include "model/book/BookSide.h"
#include "model/book/OrderBookDelta.h"
#include "model/book/OrderBookDeltas.h"
#include "model/domain/Price.h"
#include "model/domain/Quantity.h"
#include "model/domain/Rate.h"
#include "model/funding/FundingRate.h"
#include "output/report/RecordingReporter.h"
#include "quest/sink/QuestSink.h"
#include "support/QuestTestServer.h"
#include "support/collector_test_support.h"

namespace {
    using namespace std::chrono_literals;
    using namespace scoof;
    using adapter::FeedData;
    using collector::test::SOL;
    using collector::test::trade;
    using quest::QuestSink;
    using quest::test::QuestTestServer;

    class QuestTapTest: public testing::Test {
    protected:
        QuestSink& sink() {
            auto made = QuestSink::create(context, {.host = "localhost", .port = quest.port()}, {.retry_timeout = 0ms}, reporter, {.table_prefix = "rec_", .flush_every = 0ms});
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

        QuestTestServer quest;
        output::RecordingReporter reporter;
        io::IOContext context;

    private:
        std::unique_ptr<QuestSink> _sink;
    };
}

TEST_F(QuestTapTest, MakesTheTablesOfTheDataRecordedAndWritesWhatItIsHanded) {
    auto& quest_sink = sink();
    collector::QuestTap tap(quest_sink, std::vector{FeedData::Trades, FeedData::Book, FeedData::Funding});
    until_ready();

    const auto statements = quest.statements();
    ASSERT_EQ(statements.size(), 3u);
    EXPECT_TRUE(statements[0].starts_with("CREATE%20TABLE%20IF%20NOT%20EXISTS%20%22rec_trades%22")) << statements[0];
    EXPECT_TRUE(statements[1].starts_with("CREATE%20TABLE%20IF%20NOT%20EXISTS%20%22rec_books%22")) << statements[1];
    EXPECT_TRUE(statements[2].starts_with("CREATE%20TABLE%20IF%20NOT%20EXISTS%20%22rec_funding%22")) << statements[2];

    tap.take(trade(SOL, 150000, "t-1", 10ms));
    tap.take(*OrderBookDeltas::from(SOL, 3, 1, {OrderBookDelta::update(BookSide::Bid, Price(150000, 3), Quantity(15, 1))}, true, 1, 10ms, 11ms));
    tap.take(FundingRate(SOL, Rate(1, 4), 8h, std::nullopt, 10ms, 11ms));
    ASSERT_TRUE(quest_sink.flush_and_wait(5s));

    const auto lines = quest.lines();
    EXPECT_EQ(QuestTestServer::count_of(lines, "rec_trades,instrument=SOLUSDT-LINEAR.BYBIT"), 1u) << lines;
    EXPECT_EQ(QuestTestServer::count_of(lines, "rec_books,instrument=SOLUSDT-LINEAR.BYBIT"), 1u) << lines;
    EXPECT_EQ(QuestTestServer::count_of(lines, "rec_funding,instrument=SOLUSDT-LINEAR.BYBIT"), 1u) << lines;
    EXPECT_TRUE(reporter.lines(output::ReportLevel::error).empty());
}
