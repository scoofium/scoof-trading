#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"
#include "sim/data/DataSource.h"
#include "sim/data/ReaderSource.h"
#include "store/reader/QuoteReader.h"
#include "store/StoreErrc.h"
#include "store/reader/TradeReader.h"
#include "store/columns/TimeUnit.h"
#include "support/parquet_files.h"

namespace {
    using scoof::AggressorSide;
    using scoof::InstrumentId;
    using scoof::QuoteTick;
    using scoof::TradeTick;
    using scoof::sim::ReaderSource;
    using scoof::store::QuoteColumns;
    using scoof::store::QuoteReader;
    using scoof::store::StoreErrc;
    using scoof::store::TimeUnit;
    using scoof::store::TradeColumns;
    using scoof::store::TradeReader;
    using scoof::store::test::Column;
    using scoof::store::test::bools;
    using scoof::store::test::decimals;
    using scoof::store::test::dictionary_strings;
    using scoof::store::test::doubles;
    using scoof::store::test::int64s;
    using scoof::store::test::string_views;
    using scoof::store::test::strings;
    using scoof::store::test::structs;
    using scoof::store::test::temp_path;
    using scoof::store::test::timestamps;
    using scoof::store::test::write_parquet;
    using namespace std::chrono_literals;

    const InstrumentId BTC = *InstrumentId::from("BTCUSDT.BYBIT");

    // Trades of BTC, prices at precision 2 and sizes at 3, columns as named by default.
    // A file of BTC's trades as other tools write them: the aggressor in "side", no ts_local,
    // and an "instrument_id" column where the instrument is not given.
    TradeColumns btc_trades() {
        TradeColumns columns;
        columns.instrument.id = BTC;
        columns.instrument.column = "instrument_id";
        columns.time.ts_local.reset();
        columns.aggressor = "side";
        columns.price_precision = 2;
        columns.size_precision = 3;
        return columns;
    }

    class StoreReaderTest: public testing::Test {
    protected:
        void TearDown() override {
            std::filesystem::remove(path);
        }

        // Every trade of the file at `path`, and the reader, for how it ended.
        std::pair<std::vector<TradeTick>, std::optional<scoof::store::StoreError>> read_trades(const TradeColumns& columns) {
            auto reader = TradeReader::open(path, columns);
            EXPECT_TRUE(reader) << reader.error().detail;
            std::vector<TradeTick> trades;
            if (!reader) {
                return {trades, reader.error()};
            }
            while (auto trade = reader->next()) {
                trades.push_back(std::move(*trade));
            }
            EXPECT_EQ(reader->count(), trades.size());
            return {trades, reader->error()};
        }

        // A file of trades with the default columns, `price` as given.
        void write_trades(const std::shared_ptr<arrow::Array>& price) {
            const auto rows = price->length();
            std::vector<std::optional<std::int64_t>> times;
            std::vector<std::optional<std::string>> sizes;
            std::vector<std::optional<std::string>> sides;
            std::vector<std::optional<std::int64_t>> ids;
            for (std::int64_t i = 0; i < rows; ++i) {
                times.emplace_back(1000 + i);
                sizes.emplace_back("0.5");
                sides.emplace_back("buy");
                ids.emplace_back(i + 1);
            }
            write_parquet(path, {
                {"ts_venue", int64s(times)},
                {"price", price},
                {"size", strings(sizes)},
                {"side", strings(sides)},
                {"trade_id", int64s(ids)},
            });
        }

        std::filesystem::path path = temp_path("libstore_reader");
    };
}

TEST_F(StoreReaderTest, TradesComeBackWithEveryField) {
    write_parquet(path, {
        {"ts_venue", int64s({1000, 1000, 2000})},
        {"price", strings({"65000.15", "65000.2", "64999"})},
        {"size", strings({"0.125", "1", "0.001"})},
        {"side", strings({"buy", "sell", std::nullopt})},
        {"trade_id", strings({"a1", "a2", "a3"})},
    });

    const auto [trades, error] = read_trades(btc_trades());

    EXPECT_FALSE(error) << error->detail;
    ASSERT_EQ(trades.size(), 3u);
    EXPECT_EQ(trades[0].instrument_id(), BTC);
    EXPECT_EQ(trades[0].price().raw(), 6500015);
    EXPECT_EQ(trades[0].price().precision(), 2);
    EXPECT_EQ(trades[0].size().raw(), 125u);
    EXPECT_EQ(trades[0].size().precision(), 3);
    EXPECT_EQ(trades[0].aggressor(), AggressorSide::Buyer);
    EXPECT_EQ(trades[0].trade_id(), "a1");
    EXPECT_EQ(trades[0].ts_venue(), 1000ms);
    EXPECT_EQ(trades[0].ts_local(), 1000ms); // no ts_local column: the event's
    EXPECT_EQ(trades[1].price().raw(), 6500020);
    EXPECT_EQ(trades[1].aggressor(), AggressorSide::Seller);
    EXPECT_EQ(trades[2].price().raw(), 6499900);
    EXPECT_EQ(trades[2].aggressor(), AggressorSide::NoAggressor);
}

TEST_F(StoreReaderTest, PricesComeFromDoublesAsTheDecimalsTheyWereWrittenFor) {
    // 65000.15 and 0.1 + 0.2 are not exact in binary; read back, they are what was meant.
    write_trades(doubles({65000.15, 0.1 + 0.2, 1e-9, 42}));

    auto columns = btc_trades();
    columns.price_precision = 2;
    const auto [trades, error] = read_trades(columns);

    EXPECT_FALSE(error) << error->detail;
    ASSERT_EQ(trades.size(), 4u);
    EXPECT_EQ(trades[0].price().raw(), 6500015);
    EXPECT_EQ(trades[1].price().raw(), 30);
    EXPECT_EQ(trades[2].price().raw(), 0);
    EXPECT_EQ(trades[3].price().raw(), 4200);
}

TEST_F(StoreReaderTest, PricesComeFromDecimalsAndIntegersAtThePrecisionAskedFor) {
    write_trades(decimals(18, 4, {"65000.1550", "65000.1549", "-1.5"}));
    auto [from_decimals, decimal_error] = read_trades(btc_trades());
    EXPECT_FALSE(decimal_error) << decimal_error->detail;
    ASSERT_EQ(from_decimals.size(), 3u);
    EXPECT_EQ(from_decimals[0].price().raw(), 6500016); // half away from zero
    EXPECT_EQ(from_decimals[1].price().raw(), 6500015);
    EXPECT_EQ(from_decimals[2].price().raw(), -150);

    write_trades(int64s({65000, -3}));
    const auto [from_integers, integer_error] = read_trades(btc_trades());
    EXPECT_FALSE(integer_error) << integer_error->detail;
    ASSERT_EQ(from_integers.size(), 2u);
    EXPECT_EQ(from_integers[0].price().raw(), 6500000);
    EXPECT_EQ(from_integers[1].price().raw(), -300);
}

TEST_F(StoreReaderTest, TimesAreTakenInTheirUnitAndTruncatedToMilliseconds) {
    write_parquet(path, {
        {"ts_venue", timestamps(arrow::TimeUnit::NANO, {1'000'999'999, 2'000'000'000})},
        {"ts_local", int64s({1'001'500, 2'002'000})}, // microseconds, as told below
        {"price", strings({"1", "1"})},
        {"size", strings({"1", "1"})},
        {"trade_id", strings({"1", "2"})},
    });

    auto columns = btc_trades();
    columns.time.ts_local = "ts_local";
    columns.time.ts_local_unit = TimeUnit::microseconds;
    columns.aggressor.reset();
    const auto [trades, error] = read_trades(columns);

    EXPECT_FALSE(error) << error->detail;
    ASSERT_EQ(trades.size(), 2u);
    EXPECT_EQ(trades[0].ts_venue(), 1000ms);
    EXPECT_EQ(trades[0].ts_local(), 1001ms);
    EXPECT_EQ(trades[1].ts_venue(), 2000ms);
    EXPECT_EQ(trades[1].ts_local(), 2002ms);
    EXPECT_EQ(trades[0].aggressor(), AggressorSide::NoAggressor);
}

TEST_F(StoreReaderTest, FilesOfTheTimesOldNamesAreReadAsTheNewOnes) {
    write_parquet(path, {
        {"ts_event", int64s({1000})},
        {"ts_init", int64s({1005})},
        {"price", strings({"1"})},
        {"size", strings({"1"})},
        {"trade_id", strings({"1"})},
    });

    auto columns = btc_trades();
    columns.time = TradeColumns{}.time; // the names a file written here has
    columns.aggressor.reset();
    const auto [trades, error] = read_trades(columns);

    EXPECT_FALSE(error) << error->detail;
    ASSERT_EQ(trades.size(), 1u);
    EXPECT_EQ(trades[0].ts_venue(), 1000ms);
    EXPECT_EQ(trades[0].ts_local(), 1005ms);
}

TEST_F(StoreReaderTest, TheTimesNewNamesComeBeforeTheirOldOnes) {
    write_parquet(path, {
        {"ts_event", int64s({1})},
        {"ts_init", int64s({2})},
        {"ts_venue", int64s({1000})},
        {"ts_local", int64s({1005})},
        {"price", strings({"1"})},
        {"size", strings({"1"})},
        {"trade_id", strings({"1"})},
    });

    auto columns = btc_trades();
    columns.time = TradeColumns{}.time;
    columns.aggressor.reset();
    const auto [trades, error] = read_trades(columns);

    EXPECT_FALSE(error) << error->detail;
    ASSERT_EQ(trades.size(), 1u);
    EXPECT_EQ(trades[0].ts_venue(), 1000ms);
    EXPECT_EQ(trades[0].ts_local(), 1005ms);
}

TEST_F(StoreReaderTest, InstrumentsComeFromAColumnWhenNoneIsGiven) {
    write_parquet(path, {
        {"instrument_id", strings({"BTCUSDT.BYBIT", "ETHUSDT.OKX", "no-venue"})},
        {"ts_venue", int64s({1, 2, 3})},
        {"price", strings({"1", "1", "1"})},
        {"size", strings({"1", "1", "1"})},
        {"side", strings({"B", "S", "b"})},
        {"trade_id", strings({"1", "2", "3"})},
    });

    auto columns = btc_trades();
    columns.instrument.id.reset();
    const auto [trades, error] = read_trades(columns);

    ASSERT_EQ(trades.size(), 2u);
    EXPECT_EQ(trades[0].instrument_id(), BTC);
    EXPECT_EQ(trades[1].instrument_id().value(), "ETHUSDT.OKX");
    ASSERT_TRUE(error);
    EXPECT_EQ(error->errc, StoreErrc::invalid_value);
    EXPECT_NE(error->detail.find("instrument_id"), std::string::npos) << error->detail;
    EXPECT_NE(error->detail.find("row 2"), std::string::npos) << error->detail;
}

TEST_F(StoreReaderTest, BinanceTradesAreReadWithTheirOwnColumns) {
    // As Binance's trade stream is recorded: the venue's times in milliseconds, the recorder's
    // in nanoseconds, bare symbols, prices as text, and which side made the market.
    write_parquet(path, {
        {"received_time", int64s({1'791'331'200'274'448'800, 1'791'331'200'300'000'000})},
        {"symbol", strings({"SOLUSDT", "SOLUSDT"})},
        {"trade_id", int64s({2'073'559'821, 2'073'559'822})},
        {"price", strings({"120.70000000", "120.71000000"})},
        {"quantity", strings({"0.04600000", "0.17200000"})},
        {"trade_time", int64s({1'791'331'200'145, 1'791'331'200'146})},
        {"is_buyer_maker", bools({true, false})},
    });

    TradeColumns columns;
    columns.instrument.column = "symbol";
    columns.instrument.venue = "BINANCE";
    columns.time.ts_venue = "trade_time";
    columns.time.ts_local = "received_time";
    columns.time.ts_local_unit = TimeUnit::nanoseconds;
    columns.size = "quantity";
    columns.buyer_maker = "is_buyer_maker";
    columns.price_precision = 2;
    columns.size_precision = 3;
    const auto [trades, error] = read_trades(columns);

    EXPECT_FALSE(error) << error->detail;
    ASSERT_EQ(trades.size(), 2u);
    EXPECT_EQ(trades[0].instrument_id().value(), "SOLUSDT.BINANCE");
    EXPECT_EQ(trades[0].ts_venue(), 1'791'331'200'145ms);
    EXPECT_EQ(trades[0].ts_local(), 1'791'331'200'274ms);
    EXPECT_EQ(trades[0].price().raw(), 12070);
    EXPECT_EQ(trades[0].size().raw(), 46u);
    EXPECT_EQ(trades[0].trade_id(), "2073559821");
    EXPECT_EQ(trades[0].aggressor(), AggressorSide::Seller); // the buyer made the market
    EXPECT_EQ(trades[1].aggressor(), AggressorSide::Buyer);
}

TEST_F(StoreReaderTest, OneColumnMayServeSeveralFields) {
    // The venue's time is the arrival's too, and the trade id is the time: Arrow reads each
    // column once, which must not shift the columns after it.
    write_parquet(path, {
        {"ts", int64s({1000, 2000})},
        {"price", strings({"1.5", "2.5"})},
        {"size", strings({"1", "2"})},
        {"side", strings({"buy", "sell"})},
    });

    auto columns = btc_trades();
    columns.time.ts_venue = "ts";
    columns.time.ts_local = "ts";
    columns.trade_id = "ts";
    const auto [trades, error] = read_trades(columns);

    EXPECT_FALSE(error) << error->detail;
    ASSERT_EQ(trades.size(), 2u);
    EXPECT_EQ(trades[1].ts_venue(), 2000ms);
    EXPECT_EQ(trades[1].ts_local(), 2000ms);
    EXPECT_EQ(trades[1].price().raw(), 250);
    EXPECT_EQ(trades[1].size().raw(), 2000u);
    EXPECT_EQ(trades[1].aggressor(), AggressorSide::Seller);
    EXPECT_EQ(trades[1].trade_id(), "2000");
}

TEST_F(StoreReaderTest, DictionaryAndViewColumnsAreReadAsTheirValues) {
    // As pandas writes category columns and polars its strings, with nested columns of no use
    // to the reader beside them.
    write_parquet(path, {
        {"meta", structs({7, std::nullopt, 9})},
        {"instrument_id", dictionary_strings({"BTCUSDT.BYBIT", "ETHUSDT.OKX", "BTCUSDT.BYBIT"})},
        {"ts_venue", int64s({1, 2, 3})},
        {"price", string_views({"1.25", "2", "3"})},
        {"size", dictionary_strings({"1", "1", "0.5"})},
        {"side", dictionary_strings({"buy", std::nullopt, "sell"})},
        {"trade_id", string_views({"a", "b", "c"})},
    });

    auto columns = btc_trades();
    columns.instrument.id.reset();
    const auto [trades, error] = read_trades(columns);

    EXPECT_FALSE(error) << error->detail;
    ASSERT_EQ(trades.size(), 3u);
    EXPECT_EQ(trades[0].instrument_id(), BTC);
    EXPECT_EQ(trades[1].instrument_id().value(), "ETHUSDT.OKX");
    EXPECT_EQ(trades[0].price().raw(), 125);
    EXPECT_EQ(trades[2].size().raw(), 500u);
    EXPECT_EQ(trades[0].aggressor(), AggressorSide::Buyer);
    EXPECT_EQ(trades[1].aggressor(), AggressorSide::NoAggressor);
    EXPECT_EQ(trades[2].aggressor(), AggressorSide::Seller);
    EXPECT_EQ(trades[2].trade_id(), "c");
}

TEST_F(StoreReaderTest, MissingOrUnreadableColumnsFailTheOpening) {
    write_parquet(path, {
        {"ts_venue", int64s({1})},
        {"price", bools({true})},
        {"size", strings({"1"})},
        {"trade_id", strings({"1"})},
    });

    auto missing = TradeReader::open(path, btc_trades()); // the "side" column
    ASSERT_FALSE(missing);
    EXPECT_EQ(missing.error().errc, StoreErrc::missing_column);

    auto columns = btc_trades();
    columns.aggressor.reset();
    auto unreadable = TradeReader::open(path, columns);
    ASSERT_FALSE(unreadable);
    EXPECT_EQ(unreadable.error().errc, StoreErrc::unsupported_column_type);
    EXPECT_NE(unreadable.error().detail.find("price"), std::string::npos) << unreadable.error().detail;

    write_parquet(path, {
        {"ts_venue", int64s({1})},
        {"price", structs({1})},
        {"size", strings({"1"})},
        {"trade_id", strings({"1"})},
    });
    auto nested = TradeReader::open(path, columns);
    ASSERT_FALSE(nested);
    EXPECT_EQ(nested.error().errc, StoreErrc::unsupported_column_type);
}

TEST_F(StoreReaderTest, FilesThatAreNotParquetFailTheOpening) {
    EXPECT_EQ(TradeReader::open(path, btc_trades()).error().errc, StoreErrc::open_failed); // none yet

    std::ofstream(path) << "ts_venue,price\n1,2\n";
    const auto opened = TradeReader::open(path, btc_trades());
    ASSERT_FALSE(opened);
    EXPECT_EQ(opened.error().errc, StoreErrc::open_failed);
}

TEST_F(StoreReaderTest, ReadingStopsAtABadRowAndSaysWhy) {
    const auto read_bad = [this](const std::shared_ptr<arrow::Array>& price, const std::vector<std::optional<std::string>>& sides) {
        write_parquet(path, {
            {"ts_venue", int64s({1, 2, 3})},
            {"price", price},
            {"size", strings({"1", "1", "1"})},
            {"side", strings(sides)},
            {"trade_id", strings({"1", "2", "3"})},
        });
        return read_trades(btc_trades());
    };

    const auto [before_null, null] = read_bad(strings({"1", std::nullopt, "3"}), {"buy", "buy", "buy"});
    EXPECT_EQ(before_null.size(), 1u);
    ASSERT_TRUE(null);
    EXPECT_EQ(null->errc, StoreErrc::null_value);

    const auto [before_imprecise, imprecise] = read_bad(strings({"1", "2", "1e5"}), {"buy", "buy", "buy"});
    EXPECT_EQ(before_imprecise.size(), 2u);
    ASSERT_TRUE(imprecise);
    EXPECT_EQ(imprecise->errc, StoreErrc::invalid_value);

    const auto [before_side, side] = read_bad(strings({"1", "2", "3"}), {"buy", "hold", "buy"});
    EXPECT_EQ(before_side.size(), 1u);
    ASSERT_TRUE(side);
    EXPECT_EQ(side->errc, StoreErrc::invalid_value);
}

TEST_F(StoreReaderTest, RowsOfNoSizeAreNoTrades) {
    // As Binance's stream has them, where a trade it does not tell of took an id.
    write_parquet(path, {
        {"ts_venue", int64s({1, 2, 3, 4})},
        {"price", strings({"0", "65000.1", "0", "65000.2"})},
        {"size", strings({"0", "0.5", "0.000", "0.25"})},
        {"side", strings({"buy", "buy", "sell", "sell"})},
        {"trade_id", strings({"1", "2", "3", "4"})},
    });

    auto reader = TradeReader::open(path, btc_trades());
    ASSERT_TRUE(reader) << reader.error().detail;
    std::vector<std::string> ids;
    while (const auto trade = reader->next()) {
        ids.emplace_back(trade->trade_id());
    }

    EXPECT_EQ(ids, (std::vector<std::string>{"2", "4"}));
    EXPECT_EQ(reader->count(), 2u);
    EXPECT_EQ(reader->skipped(), 2u);
    EXPECT_FALSE(reader->error());
}

TEST_F(StoreReaderTest, TimeGoingBackwardsStopsTheReading) {
    write_parquet(path, {
        {"ts_venue", int64s({1, 5, 5, 4})},
        {"price", strings({"1", "1", "1", "1"})},
        {"size", strings({"1", "1", "1", "1"})},
        {"side", strings({"buy", "buy", "buy", "buy"})},
        {"trade_id", strings({"1", "2", "3", "4"})},
    });

    const auto [trades, error] = read_trades(btc_trades());

    EXPECT_EQ(trades.size(), 3u); // equal times are in order
    ASSERT_TRUE(error);
    EXPECT_EQ(error->errc, StoreErrc::time_went_backwards);
}

TEST_F(StoreReaderTest, LargeFilesAreReadAcrossRowGroupsAndBatches) {
    constexpr std::int64_t rows = 150'000; // beyond a batch of Arrow's, 64Ki rows
    std::vector<std::optional<std::int64_t>> times;
    std::vector<std::optional<double>> prices;
    std::vector<std::optional<std::string>> sides;
    for (std::int64_t i = 0; i < rows; ++i) {
        times.emplace_back(i);
        prices.emplace_back(static_cast<double>(i) / 100);
        sides.emplace_back(i % 2 == 0 ? "buy" : "sell");
    }
    write_parquet(path, {
        {"ts_venue", int64s(times)},
        {"price", doubles(prices)},
        {"size", doubles(std::vector<std::optional<double>>(rows, 0.5))},
        {"side", strings(sides)},
        {"trade_id", int64s(times)},
    }, 20'000);

    const auto [trades, error] = read_trades(btc_trades());

    EXPECT_FALSE(error) << error->detail;
    ASSERT_EQ(trades.size(), static_cast<std::size_t>(rows));
    for (std::int64_t i = 0; i < rows; i += 9'973) {
        EXPECT_EQ(trades[i].ts_venue(), std::chrono::milliseconds(i));
        EXPECT_EQ(trades[i].price().raw(), i);
        EXPECT_EQ(trades[i].trade_id(), std::to_string(i));
    }
}

TEST_F(StoreReaderTest, QuotesComeBackWithEveryField) {
    write_parquet(path, {
        {"ts_venue", timestamps(arrow::TimeUnit::MICRO, {1'000'000, 2'000'000})},
        {"bid_price", doubles({64999.5, 65000})},
        {"ask_price", doubles({65000.5, 65001})},
        {"bid_size", strings({"1.5", "2"})},
        {"ask_size", decimals(10, 3, {"0.25", "3"})},
    });

    QuoteColumns columns;
    columns.instrument.id = BTC;
    columns.time.ts_local.reset();
    columns.bid_price = "bid_price";
    columns.ask_price = "ask_price";
    columns.price_precision = 1;
    columns.size_precision = 3;
    auto reader = QuoteReader::open(path, columns);
    ASSERT_TRUE(reader) << reader.error().detail;

    const auto first = reader->next();
    const auto second = reader->next();
    EXPECT_FALSE(reader->next());
    EXPECT_FALSE(reader->error()) << reader->error()->detail;
    ASSERT_TRUE(first && second);
    EXPECT_EQ(first->instrument_id(), BTC);
    EXPECT_EQ(first->bid().raw(), 649995);
    EXPECT_EQ(first->ask().raw(), 650005);
    EXPECT_EQ(first->bid().precision(), 1);
    EXPECT_EQ(first->bid_size().raw(), 1500u);
    EXPECT_EQ(first->ask_size().raw(), 250u);
    EXPECT_EQ(first->ts_venue(), 1000ms);
    EXPECT_EQ(second->bid().raw(), 650000);
    EXPECT_EQ(second->ask_size().raw(), 3000u);
    EXPECT_EQ(second->ts_venue(), 2000ms);
}

TEST_F(StoreReaderTest, ACrossedQuoteStopsTheReading) {
    write_parquet(path, {
        {"ts_venue", int64s({1, 2})},
        {"bid_price", strings({"65000", "65001.5"})},
        {"ask_price", strings({"65000.5", "65001"})},
        {"bid_size", strings({"1", "1"})},
        {"ask_size", strings({"1", "1"})},
    });

    QuoteColumns columns;
    columns.instrument.id = BTC;
    columns.time.ts_local.reset();
    columns.bid_price = "bid_price";
    columns.ask_price = "ask_price";
    columns.price_precision = 1;
    columns.size_precision = 3;
    auto reader = QuoteReader::open(path, columns);
    ASSERT_TRUE(reader) << reader.error().detail;

    EXPECT_TRUE(reader->next());
    EXPECT_FALSE(reader->next());
    ASSERT_TRUE(reader->error());
    EXPECT_EQ(reader->error()->errc, StoreErrc::invalid_value);
    EXPECT_NE(reader->error()->detail.find("below the bid"), std::string::npos) << reader->error()->detail;
}

TEST_F(StoreReaderTest, ABacktestSourceGivesWhatTheReaderReads) {
    write_trades(strings({"1", "2"}));
    auto reader = TradeReader::open(path, btc_trades());
    ASSERT_TRUE(reader) << reader.error().detail;

    ReaderSource<TradeReader, QuoteTick, TradeTick> source(std::move(*reader));
    const auto first = source.next();
    const auto second = source.next();

    ASSERT_TRUE(first && second);
    EXPECT_EQ(std::get<TradeTick>(*first).price().raw(), 100);
    EXPECT_EQ(std::get<TradeTick>(*second).price().raw(), 200);
    EXPECT_FALSE(source.next());
    EXPECT_FALSE(source.reader().error());
    EXPECT_EQ(source.reader().count(), 2u);
}

TEST(StoreNames, NameEachValue) {
    EXPECT_EQ(to_string(StoreErrc::missing_column), "missing column");
    EXPECT_EQ(to_string(StoreErrc::time_went_backwards), "time went backwards");
    for (std::uint8_t i = 0; i <= static_cast<std::uint8_t>(StoreErrc::time_went_backwards); ++i) {
        EXPECT_NE(to_string(static_cast<StoreErrc>(i)), "?") << int{i};
    }
    EXPECT_EQ(std::format("{}", TimeUnit::microseconds), "microseconds");
}
