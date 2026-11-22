// Tests for BookRows: the book after each update, as a line of its top levels, from the first
// snapshot on.

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include "connect/ilp/IlpBuffer.h"
#include "connect/ilp/IlpTimestamp.h"
#include "model/book/BookSide.h"
#include "model/book/OrderBookDelta.h"
#include "model/book/OrderBookDeltas.h"
#include "model/domain/InstrumentId.h"
#include "model/domain/Price.h"
#include "model/domain/Quantity.h"
#include "tsdb/book/BookRows.h"

namespace {
    using namespace std::chrono_literals;
    using namespace scoof;
    using ilp::IlpBuffer;
    using ilp::IlpTimestamp;
    using ilp::IlpVersion;
    using tsdb::BookRows;
    using tsdb::TsdbErrc;

    const InstrumentId BTC = *InstrumentId::from("BTCUSDT-LINEAR.BYBIT"); // prices at 0.1, sizes at 0.001
    const InstrumentId ETH = *InstrumentId::from("ETHUSDT-LINEAR.BYBIT");

    OrderBookDelta bid(const std::int64_t price, const std::uint64_t size) {
        return OrderBookDelta::update(BookSide::Bid, Price(price, 1), Quantity(size, 3));
    }

    OrderBookDelta ask(const std::int64_t price, const std::uint64_t size) {
        return OrderBookDelta::update(BookSide::Ask, Price(price, 1), Quantity(size, 3));
    }

    OrderBookDeltas update(const InstrumentId& instrument, std::vector<OrderBookDelta> deltas, const bool snapshot, const std::uint64_t sequence,
                           const std::chrono::milliseconds at) {
        return *OrderBookDeltas::from(instrument, 1, 3, std::move(deltas), snapshot, sequence, at, at + 1ms);
    }

    // The line of a book whose sides are `bids` and `asks`, each its prices then its sizes.
    std::string book_line(const std::string_view instrument, const std::vector<double>& bids, const std::vector<double>& asks, const std::int64_t sequence,
                          const std::chrono::milliseconds at) {
        IlpBuffer buffer(IlpVersion::v3);
        const std::array<std::size_t, 2> bid_shape{2, bids.size() / 2};
        const std::array<std::size_t, 2> ask_shape{2, asks.size() / 2};
        EXPECT_TRUE(buffer.table("books")
                        .symbol("instrument", instrument)
                        .float64_array("bids", bid_shape, bids)
                        .float64_array("asks", ask_shape, asks)
                        .int64("sequence", sequence)
                        .timestamp("ts_local", IlpTimestamp{at + 1ms})
                        .at(IlpTimestamp{at}));
        return std::string(buffer.data());
    }
}

TEST(BookRowsTest, NothingIsWrittenBeforeTheFirstSnapshot) {
    BookRows rows;
    IlpBuffer buffer(IlpVersion::v3);
    const auto written = rows.write(buffer, update(BTC, {bid(670000, 1000)}, false, 1, 1ms));
    ASSERT_TRUE(written);
    EXPECT_FALSE(*written);
    EXPECT_TRUE(buffer.empty());
    EXPECT_EQ(rows.book(BTC), nullptr);
}

TEST(BookRowsTest, ASnapshotIsItsSidesBestFirstPricesThenSizes) {
    BookRows rows;
    IlpBuffer buffer(IlpVersion::v3);
    const auto written = rows.write(buffer, update(BTC, {bid(669990, 2000), bid(670000, 1000), ask(670010, 500), ask(670020, 700)}, true, 7, 5ms));
    ASSERT_TRUE(written);
    EXPECT_TRUE(*written);
    EXPECT_EQ(buffer.data(), book_line("BTCUSDT-LINEAR.BYBIT", {67000.0, 66999.0, 1.0, 2.0}, {67001.0, 67002.0, 0.5, 0.7}, 7, 5ms));
}

TEST(BookRowsTest, EachUpdateWritesTheBookAfterIt) {
    BookRows rows;
    IlpBuffer buffer(IlpVersion::v3);
    ASSERT_TRUE(rows.write(buffer, update(BTC, {bid(670000, 1000), ask(670010, 500)}, true, 1, 1ms)));
    buffer.clear();
    ASSERT_TRUE(rows.write(buffer, update(BTC, {bid(670005, 300), OrderBookDelta::remove(BookSide::Ask, Price(670010, 1)), ask(670015, 100)}, false, 2, 2ms)));
    EXPECT_EQ(buffer.data(), book_line("BTCUSDT-LINEAR.BYBIT", {67000.5, 67000.0, 0.3, 1.0}, {67001.5, 0.1}, 2, 2ms));
}

TEST(BookRowsTest, OnlyTheTopLevelsUpToTheDepthAreWritten) {
    BookRows rows(2);
    IlpBuffer buffer(IlpVersion::v3);
    ASSERT_TRUE(rows.write(buffer, update(BTC, {bid(670000, 1000), bid(669990, 2000), bid(669980, 3000), ask(670010, 500)}, true, 1, 1ms)));
    EXPECT_EQ(buffer.data(), book_line("BTCUSDT-LINEAR.BYBIT", {67000.0, 66999.0, 1.0, 2.0}, {67001.0, 0.5}, 1, 1ms));
    // All of it is kept, for when the top levels go.
    EXPECT_EQ(rows.book(BTC)->levels(BookSide::Bid), 3u);
}

TEST(BookRowsTest, AnEmptySideIsAnArrayOfNoLevels) {
    BookRows rows;
    IlpBuffer buffer(IlpVersion::v3);
    ASSERT_TRUE(rows.write(buffer, update(BTC, {bid(670000, 1000)}, true, 1, 1ms)));
    EXPECT_EQ(buffer.data(), book_line("BTCUSDT-LINEAR.BYBIT", {67000.0, 1.0}, {}, 1, 1ms));
}

TEST(BookRowsTest, EachInstrumentHasABookOfItsOwn) {
    BookRows rows;
    IlpBuffer buffer(IlpVersion::v3);
    ASSERT_TRUE(rows.write(buffer, update(BTC, {bid(670000, 1000)}, true, 1, 1ms)));
    const auto eth = rows.write(buffer, update(ETH, {bid(30000, 5000)}, false, 1, 2ms));
    ASSERT_TRUE(eth);
    EXPECT_FALSE(*eth);
    ASSERT_TRUE(rows.write(buffer, update(ETH, {ask(30010, 100)}, true, 2, 3ms)));
    EXPECT_EQ(buffer.rows(), 2u);
    EXPECT_EQ(rows.book(ETH)->levels(BookSide::Bid), 0u);
    EXPECT_EQ(rows.book(BTC)->levels(BookSide::Bid), 1u);
}

TEST(BookRowsTest, AStaleUpdateIsRefusedAndLeavesTheBook) {
    BookRows rows;
    IlpBuffer buffer(IlpVersion::v3);
    ASSERT_TRUE(rows.write(buffer, update(BTC, {bid(670000, 1000)}, true, 5, 1ms)));
    const auto refused = rows.write(buffer, update(BTC, {bid(670000, 9000)}, false, 4, 2ms));
    ASSERT_FALSE(refused);
    EXPECT_EQ(refused.error().errc, TsdbErrc::book_stale);
    EXPECT_EQ(refused.error().detail, "stale");
    EXPECT_EQ(buffer.rows(), 1u);
    EXPECT_EQ(rows.book(BTC)->best_bid()->size, Quantity(1000, 3));
    // And the next is written.
    ASSERT_TRUE(rows.write(buffer, update(BTC, {bid(670000, 2000)}, false, 6, 3ms)));
    EXPECT_EQ(buffer.rows(), 2u);
}

TEST(BookRowsTest, AnUpdateOfAnotherPrecisionForgetsTheBook) {
    BookRows rows;
    IlpBuffer buffer(IlpVersion::v3);
    ASSERT_TRUE(rows.write(buffer, update(BTC, {bid(670000, 1000)}, true, 1, 1ms)));
    const auto refused = rows.write(buffer, *OrderBookDeltas::from(BTC, 2, 3, {OrderBookDelta::update(BookSide::Bid, Price(6700000, 2), Quantity(1000, 3))}, false, 2, 2ms, 2ms));
    ASSERT_FALSE(refused);
    EXPECT_EQ(refused.error().errc, TsdbErrc::book_refused);
    EXPECT_EQ(rows.book(BTC), nullptr);
    EXPECT_EQ(buffer.rows(), 1u);
}

TEST(BookRowsTest, AForgottenBookWaitsForASnapshot) {
    BookRows rows;
    IlpBuffer buffer(IlpVersion::v3);
    ASSERT_TRUE(rows.write(buffer, update(BTC, {bid(670000, 1000)}, true, 1, 1ms)));
    rows.forget(BTC);
    const auto after = rows.write(buffer, update(BTC, {bid(670010, 1000)}, false, 2, 2ms));
    ASSERT_TRUE(after);
    EXPECT_FALSE(*after);
    EXPECT_EQ(buffer.rows(), 1u);
}

TEST(BookRowsTest, ARefusedLineSaysWhy) {
    BookRows rows;
    IlpBuffer buffer(IlpVersion::v1); // no arrays
    const auto refused = rows.write(buffer, update(BTC, {bid(670000, 1000)}, true, 1, 1ms));
    ASSERT_FALSE(refused);
    EXPECT_EQ(refused.error().errc, TsdbErrc::line_refused);
    EXPECT_TRUE(buffer.empty());
}
