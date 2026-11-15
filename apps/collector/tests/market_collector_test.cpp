// Tests for MarketCollector: a feed's items written to each instrument's files, read back.

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <string_view>
#include <format>
#include <filesystem>
#include <string>
#include <vector>

#include "adapter/common/feed/FeedData.h"
#include "collector/CollectorErrc.h"
#include "collector/DataSeen.h"
#include "collector/MarketCollector.h"
#include "model/book/BookSide.h"
#include "model/book/OrderBookDelta.h"
#include "model/book/OrderBookDeltas.h"
#include "model/domain/Rate.h"
#include "model/funding/FundingRate.h"
#include "model/tick/QuoteTick.h"
#include "store/metadata/InstrumentMetadata.h"
#include "store/reader/BookReader.h"
#include "store/reader/FundingReader.h"
#include "store/reader/QuoteReader.h"
#include "store/reader/TradeReader.h"
#include "store/recording/RecordedData.h"
#include "support/collector_test_support.h"

namespace {
    using namespace std::chrono_literals;
    using namespace scoof;
    using adapter::FeedData;
    using collector::MarketCollector;
    using collector::CollectorErrc;
    using namespace collector::test;

    class MarketCollectorTest: public testing::Test {
    protected:
        void TearDown() override {
            std::filesystem::remove_all(directory);
        }

        std::filesystem::path directory = temp_directory("collector_market_collector");
    };

    OrderBookDeltas book(std::vector<OrderBookDelta> deltas, const bool snapshot, const std::uint64_t sequence, const std::chrono::milliseconds received) {
        return *OrderBookDeltas::from(SOL, 3, 1, std::move(deltas), snapshot, sequence, received - 2ms, received);
    }
}

TEST_F(MarketCollectorTest, WritesEachDataOfAnInstrumentToFilesOfItsOwn) {
    MarketCollector collector({.directory = directory});
    for (const FeedData data: {FeedData::Trades, FeedData::Quotes, FeedData::Book, FeedData::Funding}) {
        ASSERT_TRUE(collector.add(SOL_PERPETUAL, data));
    }
    collector.start();

    collector.record(trade(SOL, 142500, "1", on_7th(10h + 1s)));
    collector.record(trade(SOL, 142510, "2", on_7th(10h + 2s)));
    collector.record(QuoteTick::from(SOL, scoof::Price<>(142500, 3), scoof::Price<>(142510, 3), scoof::Quantity<>(100, 1), scoof::Quantity<>(50, 1), on_7th(10h + 1s), on_7th(10h + 1s)).value());
    collector.record(book({OrderBookDelta::add(BookSide::Bid, Price<>(142500, 3), Quantity<>(100, 1))}, true, 10, on_7th(10h + 1s)));
    collector.record(book({OrderBookDelta::add(BookSide::Ask, Price<>(142510, 3), Quantity<>(50, 1))}, false, 11, on_7th(10h + 2s)));
    collector.record(FundingRate(SOL, Rate<>(1, 4), on_7th(16h), Price<>(142500, 3), on_7th(10h + 1s), on_7th(10h + 1s)));
    ASSERT_TRUE(collector.close());

    const auto stats = collector.stats();
    EXPECT_EQ(stats.recorded, 6u);
    EXPECT_EQ(stats.written, 6u);
    EXPECT_EQ(stats.unrecorded, 0u);
    EXPECT_EQ(stats.dropped, 0u);
    EXPECT_EQ(stats.failed, 0u);

    // A directory of the instrument's id, the files named for its symbol, the data and the hour.
    const auto files = collector.directory_of(SOL);
    EXPECT_EQ(files, directory / "SOLUSDT-LINEAR.BYBIT");
    EXPECT_EQ(file_names(files), (std::vector<std::string>{"SOLUSDT-LINEAR_funding_20261007_10.parquet", "SOLUSDT-LINEAR_orderbook_20261007_10.parquet",
                                                           "SOLUSDT-LINEAR_quotes_20261007_10.parquet", "SOLUSDT-LINEAR_trades_20261007_10.parquet"}));

    // Read back as libstore reads any file of the schemas' columns: given the precisions alone.
    store::TradeColumns trade_columns;
    trade_columns.price_precision = 3;
    trade_columns.size_precision = 1;
    const auto trades = read_all<store::TradeReader>(files / "SOLUSDT-LINEAR_trades_20261007_10.parquet", trade_columns);
    ASSERT_EQ(trades.size(), 2u);
    EXPECT_EQ(trades[1].price(), Price<>(142510, 3));
    EXPECT_EQ(trades[1].trade_id(), "2");

    store::QuoteColumns quote_columns;
    quote_columns.price_precision = 3;
    quote_columns.size_precision = 1;
    const auto quotes = read_all<store::QuoteReader>(files / "SOLUSDT-LINEAR_quotes_20261007_10.parquet", quote_columns);
    ASSERT_EQ(quotes.size(), 1u);
    EXPECT_EQ(quotes[0].ask(), Price<>(142510, 3));

    store::BookColumns book_columns;
    book_columns.price_precision = 3;
    book_columns.size_precision = 1;
    const auto books = read_all<store::BookReader>(files / "SOLUSDT-LINEAR_orderbook_20261007_10.parquet", book_columns);
    ASSERT_EQ(books.size(), 2u);
    EXPECT_TRUE(books[0].is_snapshot());
    EXPECT_EQ(books[1].sequence(), 11u);

    store::FundingColumns funding_columns;
    funding_columns.price_precision = 3;
    funding_columns.rate_precision = 4;
    const auto funding = read_all<store::FundingReader>(files / "SOLUSDT-LINEAR_funding_20261007_10.parquet", funding_columns);
    ASSERT_EQ(funding.size(), 1u);
    EXPECT_EQ(funding[0].rate(), Rate<>(1, 4));
}

TEST_F(MarketCollectorTest, EachFileSaysWhatInstrumentItIsOf) {
    MarketCollector collector({.directory = directory});
    for (const FeedData data: {FeedData::Trades, FeedData::Quotes, FeedData::Book, FeedData::Funding, FeedData::Liquidations}) {
        ASSERT_TRUE(collector.add(SOL_PERPETUAL, data));
    }
    collector.start();
    collector.record(trade(SOL, 142500, "1", on_7th(10h + 1s)));
    collector.record(book({OrderBookDelta::add(BookSide::Bid, Price<>(142500, 3), Quantity<>(100, 1))}, true, 10, on_7th(10h + 1s)));
    ASSERT_TRUE(collector.close());

    // The files of what came, a kind of nothing having none: the trades', and the books', of
    // a writer of their own, which takes the metadata as the others do.
    const auto files = collector.directory_of(SOL);
    ASSERT_EQ(file_names(files), (std::vector<std::string>{"SOLUSDT-LINEAR_orderbook_20261007_10.parquet", "SOLUSDT-LINEAR_trades_20261007_10.parquet"}));
    for (const std::string& name: file_names(files)) {
        const auto instrument = store::read_instrument(files / name);
        ASSERT_TRUE(instrument) << name << ": " << instrument.error().detail;
        EXPECT_EQ(*instrument, std::optional<scoof::Instrument>(SOL_PERPETUAL)) << name;
    }
}

TEST_F(MarketCollectorTest, CountsWhatWasNotAddedWithoutWritingIt) {
    MarketCollector collector({.directory = directory});
    ASSERT_TRUE(collector.add(SOL_PERPETUAL, FeedData::Trades));
    collector.start();

    collector.record(trade(BTC_SPOT, 650000, "1", on_7th(1s))); // another instrument
    collector.record(QuoteTick::from(SOL, scoof::Price<>(142500, 3), scoof::Price<>(142510, 3), scoof::Quantity<>(100, 1), scoof::Quantity<>(50, 1), on_7th(1s), on_7th(1s)).value()); // data not added
    collector.record(trade(SOL, 142500, "2", on_7th(1s)));
    ASSERT_TRUE(collector.close());

    EXPECT_EQ(collector.stats().recorded, 1u);
    EXPECT_EQ(collector.stats().unrecorded, 2u);
    EXPECT_EQ(file_names(collector.directory_of(SOL)), std::vector<std::string>{"SOLUSDT-LINEAR_trades_20261007_00.parquet"});
    EXPECT_FALSE(std::filesystem::exists(collector.directory_of(BTC_SPOT)));
}

TEST_F(MarketCollectorTest, CutsFilesToThePeriod) {
    MarketCollector collector({.directory = directory, .period = 15min});
    ASSERT_TRUE(collector.add(SOL_PERPETUAL, FeedData::Trades));
    collector.start();
    collector.record(trade(SOL, 142500, "1", on_7th(14min)));
    collector.record(trade(SOL, 142500, "2", on_7th(15min)));
    ASSERT_TRUE(collector.close());

    EXPECT_EQ(file_names(collector.directory_of(SOL)),
              (std::vector<std::string>{"SOLUSDT-LINEAR_trades_20261007_0000.parquet", "SOLUSDT-LINEAR_trades_20261007_0015.parquet"}));
}

TEST_F(MarketCollectorTest, RefusesWhatItCannotRecord) {
    MarketCollector collector({.directory = directory});
    const auto bars = collector.add(SOL_PERPETUAL, FeedData::Bars);
    ASSERT_FALSE(bars);
    EXPECT_EQ(bars.error().errc, CollectorErrc::not_recordable);

    ASSERT_TRUE(collector.add(SOL_PERPETUAL, FeedData::Trades));
    const auto twice = collector.add(SOL_PERPETUAL, FeedData::Trades);
    ASSERT_FALSE(twice);
    EXPECT_EQ(twice.error().errc, CollectorErrc::conflict);

    collector.start();
    const auto late = collector.add(SOL_PERPETUAL, FeedData::Quotes);
    ASSERT_FALSE(late);
    EXPECT_EQ(late.error().errc, CollectorErrc::conflict);
    ASSERT_TRUE(collector.close());
}

TEST_F(MarketCollectorTest, RefusesAPeriodThatDoesNotDivideADay) {
    MarketCollector collector({.directory = directory, .period = 7min});
    const auto added = collector.add(SOL_PERPETUAL, FeedData::Trades);
    ASSERT_FALSE(added);
    EXPECT_EQ(added.error().errc, CollectorErrc::invalid_value);
    ASSERT_TRUE(collector.close());
}

TEST_F(MarketCollectorTest, EachSeenSaysWhatWasGivenOfEachKindAdded) {
    MarketCollector collector({.directory = directory});
    ASSERT_TRUE(collector.add(SOL_PERPETUAL, FeedData::Trades));
    ASSERT_TRUE(collector.add(SOL_PERPETUAL, FeedData::Quotes));
    collector.start();
    collector.record(trade(SOL, 142500, "1", on_7th(10h + 1s)));
    collector.record(trade(SOL, 142510, "2", on_7th(10h + 3s)));
    // Of a kind not added, and of an instrument not added: counted, not seen.
    collector.record(FundingRate(SOL, Rate<>(1, 4), on_7th(16h), Price<>(142500, 3), on_7th(10h + 2s), on_7th(10h + 2s)));
    collector.record(trade(BTC_SPOT, 142500, "3", on_7th(10h + 4s)));

    std::vector<std::string> seen;
    collector.each_seen([&seen](const std::string_view instrument, const store::RecordedData data, const collector::DataSeen& of) {
        seen.push_back(std::format("{} {} {} {}", instrument, store::file_kind(data), of.items, of.last ? std::to_string(of.last->count()) : "none"));
    });
    std::ranges::sort(seen);
    EXPECT_EQ(seen, (std::vector<std::string>{
                        std::format("SOLUSDT-LINEAR.BYBIT quotes 0 none"),
                        std::format("SOLUSDT-LINEAR.BYBIT trades 2 {}", on_7th(10h + 3s).count()),
                    }));
    EXPECT_EQ(collector.stats().unrecorded, 2u);
    ASSERT_TRUE(collector.close());
}
