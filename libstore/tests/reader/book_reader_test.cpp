// Tests for BookReader: that the rows of a file of order book updates, a level each, come back
// an update at a time, and build the book they were recorded of.

#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "model/book/BookSide.h"
#include "model/book/OrderBook.h"
#include "model/book/OrderBookDeltas.h"
#include "model/domain/InstrumentId.h"
#include "model/domain/Price.h"
#include "model/domain/Quantity.h"
#include "store/reader/BookReader.h"
#include "store/StoreErrc.h"
#include "store/columns/BookColumns.h"
#include "support/parquet_files.h"

namespace {
    using scoof::BookSide;
    using scoof::InstrumentId;
    using scoof::OrderBook;
    using scoof::OrderBookDeltas;
    using scoof::Price;
    using scoof::Quantity;
    using scoof::store::BookColumns;
    using scoof::store::BookReader;
    using scoof::store::StoreErrc;
    using scoof::store::test::int64s;
    using scoof::store::test::strings;
    using scoof::store::test::temp_path;
    using scoof::store::test::write_parquet;
    using namespace std::chrono_literals;

    const InstrumentId BTC = *InstrumentId::from("BTCUSDT.BYBIT");

    // Books of BTC, prices at precision 1 and sizes at 3, columns as named by default, but for
    // the arrival times the files here have none of.
    BookColumns btc_books() {
        BookColumns columns;
        columns.instrument.id = BTC;
        columns.time.ts_local.reset();
        columns.price_precision = 1;
        columns.size_precision = 3;
        return columns;
    }

    // A row of a file: a level of an update.
    struct Level final {
        std::int64_t time;
        std::string kind;
        std::int64_t sequence;
        std::string side;
        std::string price;
        std::string size;
    };

    class BookReaderTest: public testing::Test {
    protected:
        void TearDown() override {
            std::filesystem::remove(path);
        }

        // A file of `levels`, a row each, with the default columns.
        void write_levels(const std::vector<Level>& levels) {
            std::vector<std::optional<std::int64_t>> times;
            std::vector<std::optional<std::int64_t>> sequences;
            std::vector<std::optional<std::string>> kinds;
            std::vector<std::optional<std::string>> sides;
            std::vector<std::optional<std::string>> prices;
            std::vector<std::optional<std::string>> sizes;
            for (const Level& level: levels) {
                times.emplace_back(level.time);
                sequences.emplace_back(level.sequence);
                kinds.emplace_back(level.kind);
                sides.emplace_back(level.side);
                prices.emplace_back(level.price);
                sizes.emplace_back(level.size);
            }
            write_parquet(path, {
                {"ts_venue", int64s(times)},
                {"kind", strings(kinds)},
                {"sequence", int64s(sequences)},
                {"side", strings(sides)},
                {"price", strings(prices)},
                {"size", strings(sizes)},
            });
        }

        // Every update of the file at `path`, and how the reading ended.
        std::pair<std::vector<OrderBookDeltas>, std::optional<scoof::store::StoreError>> read_updates(const BookColumns& columns) {
            auto reader = BookReader::open(path, columns);
            EXPECT_TRUE(reader) << reader.error().detail;
            std::vector<OrderBookDeltas> updates;
            if (!reader) {
                return {std::move(updates), reader.error()};
            }
            while (auto update = reader->next()) {
                updates.push_back(std::move(*update));
            }
            EXPECT_EQ(reader->count(), updates.size());
            return {std::move(updates), reader->error()};
        }

        std::filesystem::path path = temp_path("libstore_book_reader");
    };
}

TEST_F(BookReaderTest, TheRowsOfAnUpdateComeBackTogether) {
    write_levels({
        {1000, "snapshot", 10, "bid", "65000.0", "1.5"},
        {1000, "snapshot", 10, "bid", "64999.5", "2"},
        {1000, "snapshot", 10, "ask", "65000.5", "0.25"},
        {1100, "update", 11, "ask", "65000.5", "0.75"},
        {1100, "update", 12, "bid", "64999.5", "0"}, // of the same time, but another update
        {1100, "update", 12, "bid", "64999.0", "4"},
    });
    const auto [updates, error] = read_updates(btc_books());
    EXPECT_FALSE(error) << error->detail;
    ASSERT_EQ(updates.size(), 3u);

    EXPECT_TRUE(updates[0].is_snapshot());
    EXPECT_EQ(updates[0].instrument_id(), BTC);
    EXPECT_EQ(updates[0].sequence(), 10u);
    EXPECT_EQ(updates[0].ts_venue(), 1000ms);
    ASSERT_EQ(updates[0].deltas().size(), 3u);
    EXPECT_EQ(updates[0].deltas()[0].side(), BookSide::Bid);
    EXPECT_EQ(updates[0].deltas()[0].price(), Price<>(650000, 1));
    EXPECT_EQ(updates[0].deltas()[0].size(), Quantity<>(1500, 3));
    EXPECT_EQ(updates[0].deltas()[2].side(), BookSide::Ask);

    EXPECT_FALSE(updates[1].is_snapshot());
    EXPECT_EQ(updates[1].sequence(), 11u);
    EXPECT_EQ(updates[1].deltas().size(), 1u);
    EXPECT_EQ(updates[2].sequence(), 12u);
    EXPECT_EQ(updates[2].ts_venue(), 1100ms);
    EXPECT_EQ(updates[2].deltas().size(), 2u);
}

TEST_F(BookReaderTest, TheUpdatesBuildTheBookTheyWereRecordedOf) {
    write_levels({
        {1000, "snapshot", 10, "bid", "65000.0", "1.5"},
        {1000, "snapshot", 10, "bid", "64999.5", "2"},
        {1000, "snapshot", 10, "ask", "65000.5", "0.25"},
        {1000, "snapshot", 10, "ask", "65001.0", "3"},
        {1100, "update", 11, "bid", "65000.0", "0"},    // the best bid goes: a level of no size
        {1100, "update", 11, "ask", "65000.5", "0.75"}, // the best ask is resized
        {1200, "update", 12, "bid", "65000.2", "5"},    // a new best bid
    });
    const auto [updates, error] = read_updates(btc_books());
    EXPECT_FALSE(error) << error->detail;
    ASSERT_EQ(updates.size(), 3u);

    OrderBook book(BTC, 1, 3);
    ASSERT_TRUE(book.apply(updates[0]));
    EXPECT_EQ(book.best_bid()->price, Price<>(650000, 1));
    EXPECT_EQ(book.levels(BookSide::Bid), 2u);

    ASSERT_TRUE(book.apply(updates[1]));
    EXPECT_EQ(book.levels(BookSide::Bid), 1u);
    EXPECT_EQ(book.best_bid()->price, Price<>(649995, 1));
    EXPECT_EQ(book.best_ask()->size, Quantity<>(750, 3));

    ASSERT_TRUE(book.apply(updates[2]));
    EXPECT_EQ(book.best_bid()->price, Price<>(650002, 1));
    EXPECT_EQ(book.sequence(), 12u);
    // A later snapshot would replace it; an update read again is out of turn.
    EXPECT_FALSE(book.apply(updates[1]));
}

TEST_F(BookReaderTest, WithoutNumbersAnUpdateIsTheRowsOfOneTime) {
    write_levels({
        {1000, "update", 0, "b", "65000.0", "1"},
        {1000, "update", 0, "A", "65000.5", "1"},
        {1100, "update", 0, "Sell", "65001.0", "2"},
        {1100, "update", 0, "BUY", "64999.0", "2"},
    });
    BookColumns columns = btc_books();
    columns.sequence.reset();
    columns.kind.reset(); // every row an update's
    const auto [updates, error] = read_updates(columns);
    EXPECT_FALSE(error) << error->detail;
    ASSERT_EQ(updates.size(), 2u);
    EXPECT_FALSE(updates[0].is_snapshot());
    EXPECT_EQ(updates[0].sequence(), 0u);
    ASSERT_EQ(updates[0].deltas().size(), 2u);
    // Sides by their first letter, or as buy and sell, in any case.
    EXPECT_EQ(updates[0].deltas()[0].side(), BookSide::Bid);
    EXPECT_EQ(updates[0].deltas()[1].side(), BookSide::Ask);
    EXPECT_EQ(updates[1].deltas()[0].side(), BookSide::Ask);
    EXPECT_EQ(updates[1].deltas()[1].side(), BookSide::Bid);
}

TEST_F(BookReaderTest, ABinanceDepthRecordingIsReadWithItsOwnColumns) {
    write_parquet(path, {
        {"received_time", int64s({1791331200000000000, 1791331200000000000, 1791331200100000000})},
        {"event_time", int64s({1791331199695, 1791331199695, 1791331199895})},
        {"symbol", strings({"SOLUSDT", "SOLUSDT", "SOLUSDT"})},
        {"event_type", strings({"snapshot", "snapshot", "update"})},
        {"final_update_id", int64s({30277991318, 30277991318, 30277991324})},
        {"side", strings({"bid", "ask", "bid"})},
        {"price", strings({"120.70000000", "120.71000000", "120.70000000"})},
        {"quantity", strings({"297.59700000", "259.13100000", "0.00000000"})},
    });
    BookColumns columns;
    columns.instrument.column = "symbol";
    columns.instrument.venue = "BINANCE";
    columns.time.ts_venue = "event_time";
    columns.time.ts_local = "received_time";
    columns.time.ts_local_unit = scoof::store::TimeUnit::nanoseconds;
    columns.size = "quantity";
    columns.kind = "event_type";
    columns.sequence = "final_update_id";
    columns.price_precision = 2;
    columns.size_precision = 3;
    const auto [updates, error] = read_updates(columns);
    EXPECT_FALSE(error) << error->detail;
    ASSERT_EQ(updates.size(), 2u);
    EXPECT_EQ(updates[0].instrument_id().value(), "SOLUSDT.BINANCE");
    EXPECT_TRUE(updates[0].is_snapshot());
    EXPECT_EQ(updates[0].sequence(), 30277991318u);
    EXPECT_EQ(updates[0].ts_venue(), 1791331199695ms);
    EXPECT_EQ(updates[0].ts_local(), 1791331200000ms);
    EXPECT_EQ(updates[0].deltas()[0].price(), Price<>(12070, 2));
    EXPECT_EQ(updates[0].deltas()[0].size(), Quantity<>(297597, 3));
    EXPECT_EQ(updates[1].deltas()[0].size(), Quantity<>(0, 3));
}

TEST_F(BookReaderTest, ReadingStopsAtABadRowAndTheUpdateItWasOfIsNotGiven) {
    write_levels({
        {1000, "snapshot", 10, "bid", "65000.0", "1"},
        {1100, "update", 11, "ask", "65000.5", "1"},
        {1100, "update", 11, "middle", "65000.7", "1"},
        {1200, "update", 12, "bid", "64999.0", "1"},
    });
    auto reader = BookReader::open(path, btc_books());
    ASSERT_TRUE(reader) << reader.error().detail;
    const auto snapshot = reader->next();
    ASSERT_TRUE(snapshot);
    EXPECT_TRUE(snapshot->is_snapshot());
    EXPECT_FALSE(reader->next()); // the update with the bad row, whole
    ASSERT_TRUE(reader->error());
    EXPECT_EQ(reader->error()->errc, StoreErrc::invalid_value);
    EXPECT_NE(reader->error()->detail.find("'middle' is not a side"), std::string::npos);
    EXPECT_FALSE(reader->next()); // it stays failed
    EXPECT_EQ(reader->count(), 1u);
}

TEST_F(BookReaderTest, TimeGoingBackwardsStopsTheReading) {
    write_levels({
        {1100, "update", 11, "bid", "65000.0", "1"},
        {1000, "update", 12, "bid", "64999.0", "1"},
    });
    const auto [updates, error] = read_updates(btc_books());
    ASSERT_TRUE(error);
    EXPECT_EQ(error->errc, StoreErrc::time_went_backwards);
    EXPECT_TRUE(updates.empty()); // the first was still being gathered when the second failed
}

TEST_F(BookReaderTest, AMissingColumnFailsTheOpening) {
    write_levels({{1000, "update", 1, "bid", "65000.0", "1"}});
    BookColumns columns = btc_books();
    columns.sequence = "update_id";
    const auto reader = BookReader::open(path, columns);
    ASSERT_FALSE(reader);
    EXPECT_EQ(reader.error().errc, StoreErrc::missing_column);
}
