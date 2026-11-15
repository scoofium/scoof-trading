// Tests for ParquetWriter: what it writes for each type with a model Schema, read back by the
// store's own readers and by Arrow, as other tools would.

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <arrow/api.h>
#include <arrow/io/file.h>
#include <arrow/util/compression.h>
#include <arrow/util/decimal.h>
#include <parquet/arrow/reader.h>
#include <parquet/file_reader.h>
#include <parquet/metadata.h>

#include "model/bar/Bar.h"
#include "model/book/BookSide.h"
#include "model/book/OrderBook.h"
#include "model/book/OrderBookDelta.h"
#include "model/book/OrderBookDeltas.h"
#include "model/bar/BarType.h"
#include "model/domain/Currency.h"
#include "model/domain/Identifier.h"
#include "model/domain/InstrumentId.h"
#include "model/domain/Money.h"
#include "model/domain/Price.h"
#include "model/domain/Quantity.h"
#include "model/domain/Rate.h"
#include "model/funding/FundingRate.h"
#include "model/liquidation/Liquidation.h"
#include "model/order/event/OrderFilled.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"
#include "store/reader/BookReader.h"
#include "store/reader/FundingReader.h"
#include "store/reader/LiquidationReader.h"
#include "store/reader/QuoteReader.h"
#include "store/reader/TradeReader.h"
#include "store/writer/BookWriter.h"
#include "store/writer/ParquetWriter.h"
#include "support/parquet_files.h"

namespace {
    using namespace std::chrono_literals;
    using namespace scoof;
    using store::ParquetWriter;
    using store::ParquetWriterOptions;
    using store::StoreErrc;
    using store::test::check;
    using store::test::temp_path;

    const InstrumentId BTC = *InstrumentId::from("BTCUSDT-LINEAR.BYBIT"); // prices at 0.1, sizes at 0.001

    TradeTick trade(const std::int64_t price, const AggressorSide aggressor, const std::string_view id, const std::chrono::milliseconds at) {
        return *TradeTick::from(BTC, Price<>(price, 1), Quantity<>(1200, 3), aggressor, id, at, at + 1ms);
    }

    // A decimal column's value as its unscaled digits and its column's scale, as Arrow's own
    // formatting writes small ones with an exponent.
    std::pair<std::string, std::int32_t> decimal_at(const arrow::Table& table, const std::string_view column, const std::int64_t row) {
        const auto array = std::static_pointer_cast<arrow::Decimal128Array>(table.GetColumnByName(std::string(column))->chunk(0));
        return {arrow::Decimal128(array->GetValue(row)).ToIntegerString(), static_cast<const arrow::Decimal128Type&>(*array->type()).scale()};
    }

    // The whole file at `path`, as Arrow reads it.
    std::shared_ptr<arrow::Table> table_of(const std::filesystem::path& path) {
        auto file = check(arrow::io::ReadableFile::Open(path.string()));
        auto reader = check(parquet::arrow::OpenFile(file, arrow::default_memory_pool()));
        return check(reader->ReadTable());
    }

    int row_groups_of(const std::filesystem::path& path) {
        auto file = check(arrow::io::ReadableFile::Open(path.string()));
        auto reader = check(parquet::arrow::OpenFile(file, arrow::default_memory_pool()));
        return reader->num_row_groups();
    }

    class ParquetWriterTest: public testing::Test {
    protected:
        void TearDown() override {
            std::filesystem::remove(path);
        }

        template<typename T>
        void write_all(const std::vector<T>& items, ParquetWriterOptions options = {}) {
            auto writer = ParquetWriter<T>::create(path, std::move(options));
            ASSERT_TRUE(writer) << writer.error().detail;
            for (const T& item: items) {
                const auto written = writer->write(item);
                ASSERT_TRUE(written) << written.error().detail;
            }
            EXPECT_EQ(writer->rows(), items.size());
            const auto closed = writer->close();
            ASSERT_TRUE(closed) << closed.error().detail;
        }

        // The trades of the file at `path`, as TradeReader reads a file ParquetWriter wrote: by
        // its default columns, given only the precisions.
        std::vector<TradeTick> read_trades() {
            store::TradeColumns columns;
            columns.price_precision = 1;
            columns.size_precision = 3;
            auto reader = store::TradeReader::open(path, columns);
            EXPECT_TRUE(reader) << reader.error().detail;
            std::vector<TradeTick> trades;
            while (reader) {
                auto next = reader->next();
                if (!next) {
                    EXPECT_FALSE(reader->error()) << reader->error()->detail;
                    break;
                }
                trades.push_back(std::move(*next));
            }
            return trades;
        }

        std::filesystem::path path = temp_path("libstore_parquet_writer");
    };
}

TEST(SchemaColumnsTest, TheReadersDefaultToTheSchemasNames) {
    const store::TradeColumns trades;
    EXPECT_EQ(trades.instrument.column, "instrument");
    EXPECT_EQ(trades.time.ts_venue, "ts_venue");
    EXPECT_EQ(trades.time.ts_local, "ts_local");
    EXPECT_EQ(trades.aggressor, "aggressor");
    EXPECT_EQ(trades.trade_id, "trade_id");

    const store::QuoteColumns quotes;
    EXPECT_EQ(quotes.bid_price, "bid");
    EXPECT_EQ(quotes.ask_size, "ask_size");

    const store::FundingColumns funding;
    EXPECT_EQ(funding.rate, "rate");
    EXPECT_EQ(funding.funding_time, "funding_time");
    EXPECT_EQ(funding.mark_price, "mark_price");

    const store::LiquidationColumns liquidations;
    EXPECT_EQ(liquidations.side, "side");
    EXPECT_EQ(liquidations.price, "price");
    EXPECT_EQ(liquidations.size, "size");

    const store::BookColumns books;
    EXPECT_EQ(books.instrument.column, "instrument");
    EXPECT_EQ(books.time.ts_local, "ts_local");
    EXPECT_EQ(books.kind, "kind");
    EXPECT_EQ(books.snapshot_kind, "snapshot");
    EXPECT_EQ(books.sequence, "sequence");
    EXPECT_EQ(books.side, "side");
}

TEST_F(ParquetWriterTest, TradesAreReadBackByTheTradeReader) {
    write_all(std::vector{trade(670005, AggressorSide::Buyer, "t-1", 1000ms), trade(670010, AggressorSide::Seller, "t-2", 1001ms),
                          trade(670000, AggressorSide::NoAggressor, "t-3", 1002ms)});

    const auto trades = read_trades();
    ASSERT_EQ(trades.size(), 3u);
    EXPECT_EQ(trades[0].instrument_id(), BTC);
    EXPECT_EQ(trades[0].price(), Price<>(670005, 1));
    EXPECT_EQ(trades[0].size(), Quantity<>(1200, 3));
    EXPECT_EQ(trades[0].aggressor(), AggressorSide::Buyer);
    EXPECT_EQ(trades[0].trade_id(), "t-1");
    EXPECT_EQ(trades[0].ts_venue(), 1000ms);
    EXPECT_EQ(trades[0].ts_local(), 1001ms);
    EXPECT_EQ(trades[1].aggressor(), AggressorSide::Seller);
    EXPECT_EQ(trades[2].aggressor(), AggressorSide::NoAggressor);
}

TEST_F(ParquetWriterTest, ColumnsAreOfTypesOtherToolsRead) {
    write_all(std::vector{trade(670005, AggressorSide::Buyer, "t-1", 1000ms)});

    const auto table = table_of(path);
    const auto& schema = *table->schema();
    ASSERT_EQ(schema.num_fields(), 7);
    EXPECT_EQ(schema.field(0)->name(), "instrument");
    EXPECT_TRUE(schema.field(0)->type()->Equals(arrow::utf8()));
    EXPECT_TRUE(schema.field(1)->type()->Equals(arrow::decimal128(18, 1))); // price
    EXPECT_TRUE(schema.field(2)->type()->Equals(arrow::decimal128(18, 3))); // size
    EXPECT_TRUE(schema.field(3)->type()->Equals(arrow::utf8()));            // aggressor
    EXPECT_TRUE(schema.field(5)->type()->Equals(arrow::timestamp(arrow::TimeUnit::MILLI, "UTC")));
    EXPECT_FALSE(schema.field(1)->nullable());

    const auto aggressor = std::static_pointer_cast<arrow::StringArray>(table->column(3)->chunk(0));
    EXPECT_EQ(aggressor->GetView(0), "buyer");
    const auto price = std::static_pointer_cast<arrow::Decimal128Array>(table->column(1)->chunk(0));
    EXPECT_EQ(price->FormatValue(0), "67000.5");
}

TEST_F(ParquetWriterTest, ColumnsAreEncodedForWhatTheyHold) {
    write_all(std::vector{trade(670005, AggressorSide::Buyer, "t-1", 1000ms), trade(670010, AggressorSide::Seller, "t-2", 1003ms)});

    // What each column is stored as, and how, from the file's metadata, as other tools see it.
    const auto reader = parquet::ParquetFileReader::OpenFile(path.string());
    const auto row_group = reader->metadata()->RowGroup(0);
    const auto encoded = [&](const int column, const parquet::Encoding::type encoding) {
        return std::ranges::contains(row_group->ColumnChunk(column)->encodings(), encoding);
    };
    // Text by a dictionary, so that the instrument, the same in every row, costs next to nothing.
    EXPECT_TRUE(encoded(0, parquet::Encoding::RLE_DICTIONARY));
    // Decimals as INT64, split by byte.
    EXPECT_EQ(row_group->ColumnChunk(1)->type(), parquet::Type::INT64);
    EXPECT_TRUE(encoded(1, parquet::Encoding::BYTE_STREAM_SPLIT));
    EXPECT_FALSE(encoded(1, parquet::Encoding::RLE_DICTIONARY));
    // Times by their differences.
    EXPECT_TRUE(encoded(5, parquet::Encoding::DELTA_BINARY_PACKED));
    EXPECT_FALSE(encoded(5, parquet::Encoding::RLE_DICTIONARY));
    EXPECT_EQ(row_group->ColumnChunk(1)->compression(), arrow::Compression::ZSTD);

    // And read back as they were written.
    const auto trades = read_trades();
    ASSERT_EQ(trades.size(), 2u);
    EXPECT_EQ(trades[1].price(), Price<>(670010, 1));
    EXPECT_EQ(trades[1].ts_local(), 1004ms);
}

TEST_F(ParquetWriterTest, QuotesAreReadBackByTheQuoteReader) {
    write_all(std::vector{QuoteTick::from(BTC, scoof::Price<>(670000, 1), scoof::Price<>(670005, 1), scoof::Quantity<>(1500, 3), scoof::Quantity<>(20, 3), 5ms, 6ms).value()});

    store::QuoteColumns columns; // its defaults are the schema's columns
    columns.price_precision = 1;
    columns.size_precision = 3;
    auto reader = store::QuoteReader::open(path, columns);
    ASSERT_TRUE(reader) << reader.error().detail;
    const auto quote = reader->next();
    ASSERT_TRUE(quote) << (reader->error() ? reader->error()->detail : "no quote");
    EXPECT_EQ(quote->bid(), Price<>(670000, 1));
    EXPECT_EQ(quote->ask(), Price<>(670005, 1));
    EXPECT_EQ(quote->ask_size(), Quantity<>(20, 3));
    EXPECT_EQ(quote->ts_local(), 6ms);
    EXPECT_FALSE(reader->next());
}

TEST_F(ParquetWriterTest, AFundingRateWithoutAMarkPriceHasANull) {
    // The second rate's 0.0000001 is one Arrow writes with an exponent; the reader must not.
    write_all(std::vector{FundingRate(BTC, Rate<>(-125, 6), 8h, Price<>(670012, 1), 1ms, 2ms), FundingRate(BTC, Rate<>(1, 7), 16h, std::nullopt, 3ms, 4ms)});

    const auto table = table_of(path);
    EXPECT_TRUE(table->schema()->GetFieldByName("mark_price")->nullable());
    EXPECT_FALSE(table->schema()->GetFieldByName("rate")->nullable());

    store::FundingColumns columns; // its defaults are the schema's columns
    columns.rate_precision = 7;
    columns.price_precision = 1;
    auto reader = store::FundingReader::open(path, columns);
    ASSERT_TRUE(reader) << reader.error().detail;
    const auto marked = reader->next();
    const auto unmarked = reader->next();
    ASSERT_TRUE(marked && unmarked) << (reader->error() ? reader->error()->detail : "too few rates");
    EXPECT_EQ(marked->rate(), Rate<>(-1250, 7));
    EXPECT_EQ(unmarked->rate(), Rate<>(1, 7));
    EXPECT_EQ(marked->funding_time(), 8h);
    EXPECT_EQ(marked->mark_price(), Price<>(670012, 1));
    EXPECT_FALSE(unmarked->mark_price());
}

TEST_F(ParquetWriterTest, LiquidationsAreReadBackByTheLiquidationReader) {
    write_all(std::vector{*Liquidation::from(BTC, PositionSide::Long, Price<>(670005, 1), Quantity<>(25, 3), 1ms, 2ms),
                          *Liquidation::from(BTC, PositionSide::Short, Price<>(671000, 1), Quantity<>(1, 3), 3ms, 4ms)});

    const auto table = table_of(path);
    EXPECT_TRUE(table->schema()->GetFieldByName("side")->type()->Equals(arrow::utf8()));
    EXPECT_EQ(std::static_pointer_cast<arrow::StringArray>(table->GetColumnByName("side")->chunk(0))->GetView(0), "long");

    store::LiquidationColumns columns; // its defaults are the schema's columns
    columns.price_precision = 1;
    columns.size_precision = 3;
    auto reader = store::LiquidationReader::open(path, columns);
    ASSERT_TRUE(reader) << reader.error().detail;
    const auto first = reader->next();
    const auto second = reader->next();
    ASSERT_TRUE(first && second) << (reader->error() ? reader->error()->detail : "too few liquidations");
    EXPECT_FALSE(reader->next());
    EXPECT_FALSE(reader->error());
    EXPECT_EQ(first->instrument_id(), BTC);
    EXPECT_EQ(first->side(), PositionSide::Long);
    EXPECT_EQ(first->price(), Price<>(670005, 1));
    EXPECT_EQ(first->size(), Quantity<>(25, 3));
    EXPECT_EQ(first->ts_venue(), 1ms);
    EXPECT_EQ(first->ts_local(), 2ms);
    EXPECT_EQ(second->side(), PositionSide::Short);
    EXPECT_EQ(reader->count(), 2u);
}

TEST_F(ParquetWriterTest, LiquidationsPushedOutOfOrderAreReadInTheOrderOfTheirTimes) {
    // As OKX pushes them now and then, and the collector writes them: as they came.
    const auto at = [](const std::chrono::milliseconds venue, const std::int64_t price) {
        return *Liquidation::from(BTC, PositionSide::Long, Price<>(price, 1), Quantity<>(1, 3), venue, venue + 1s);
    };
    write_all(std::vector{at(1000ms, 1), at(1600ms, 2), at(1200ms, 3), at(1600ms, 4), at(2000ms, 5)});

    store::LiquidationColumns columns;
    columns.price_precision = 1;
    columns.size_precision = 3;
    auto reader = store::LiquidationReader::open(path, columns);
    ASSERT_TRUE(reader) << reader.error().detail;
    std::vector<std::int64_t> prices;
    while (const auto next = reader->next()) {
        prices.push_back(next->price().raw());
    }
    EXPECT_FALSE(reader->error());
    EXPECT_EQ(prices, (std::vector<std::int64_t>{1, 3, 2, 4, 5})); // those of one time as written
    EXPECT_EQ(reader->count(), 5u);
}

TEST_F(ParquetWriterTest, FillsAreWrittenThoughNotReadBack) {
    const OrderFilled fill{.client_order_id = *ClientOrderId::from("o-1"),
                           .venue_order_id = *VenueOrderId::from("v-1"),
                           .instrument_id = BTC,
                           .trade_id = *TradeId::from("t-1"),
                           .side = OrderSide::Sell,
                           .last_quantity = Quantity<>(1200, 3),
                           .last_price = Price<>(670005, 1),
                           .liquidity_side = LiquiditySide::Maker,
                           .commission = Money<>(-25, 8),
                           .commission_currency = *Currency::from(8, "USDT"),
                           .ts_venue = 7ms,
                           .ts_local = 8ms};
    write_all(std::vector{fill});

    const auto table = table_of(path);
    ASSERT_EQ(table->num_rows(), 1);
    ASSERT_EQ(table->num_columns(), 12);
    EXPECT_EQ(std::static_pointer_cast<arrow::StringArray>(table->GetColumnByName("side")->chunk(0))->GetView(0), "sell");
    EXPECT_EQ(std::static_pointer_cast<arrow::StringArray>(table->GetColumnByName("liquidity")->chunk(0))->GetView(0), "maker");
    EXPECT_EQ(decimal_at(*table, "commission", 0), (std::pair<std::string, std::int32_t>{"-25", 8})); // -0.00000025
    EXPECT_EQ(std::static_pointer_cast<arrow::StringArray>(table->GetColumnByName("commission_currency")->chunk(0))->GetView(0), "USDT");
}

TEST_F(ParquetWriterTest, ADecimalColumnTakesTheFinestPrecisionOfTheFirstRowGroup) {
    // A price at 0 decimals before one at 1, in one row group: the column is at 1, and the
    // first is rescaled, exactly.
    const auto whole = *TradeTick::from(BTC, Price<>(67001, 0), Quantity<>(1, 3), AggressorSide::Buyer, "t-1", 1ms, 1ms);
    write_all(std::vector{whole, trade(670005, AggressorSide::Buyer, "t-2", 2ms)});

    const auto price = std::static_pointer_cast<arrow::Decimal128Array>(table_of(path)->column(1)->chunk(0));
    EXPECT_EQ(price->FormatValue(0), "67001.0");
    EXPECT_EQ(price->FormatValue(1), "67000.5");
}

TEST_F(ParquetWriterTest, AValueFinerThanItsColumnFailsUnlessTheScaleIsGiven) {
    const auto finer = *TradeTick::from(BTC, Price<>(6700055, 2), Quantity<>(1, 3), AggressorSide::Buyer, "t-2", 2ms, 2ms);
    {
        // Each row its own row group: the first sets the column at 1 decimal.
        auto writer = ParquetWriter<TradeTick>::create(path, {.row_group_rows = 1});
        ASSERT_TRUE(writer);
        ASSERT_TRUE(writer->write(trade(670005, AggressorSide::Buyer, "t-1", 1ms)));
        const auto refused = writer->write(finer);
        ASSERT_FALSE(refused);
        EXPECT_EQ(refused.error().errc, StoreErrc::invalid_value);
        EXPECT_NE(refused.error().detail.find("price, row 1"), std::string::npos) << refused.error().detail;
    }

    ParquetWriterOptions options{.row_group_rows = 1};
    options.scales.emplace("price", 2);
    write_all(std::vector{trade(670005, AggressorSide::Buyer, "t-1", 1ms), finer}, std::move(options));
    const auto price = std::static_pointer_cast<arrow::Decimal128Array>(table_of(path)->column(1)->chunk(0));
    EXPECT_EQ(price->FormatValue(0), "67000.50");
}

TEST_F(ParquetWriterTest, RowsAreWrittenInRowGroupsOfTheSizeAsked) {
    std::vector<TradeTick> trades;
    for (int i = 0; i < 5; ++i) {
        trades.push_back(trade(670000 + i, AggressorSide::Buyer, "t-" + std::to_string(i), std::chrono::milliseconds(1000 + i)));
    }
    write_all(trades, {.row_group_rows = 2});
    EXPECT_EQ(row_groups_of(path), 3);
    EXPECT_EQ(read_trades().size(), 5u);
}

TEST_F(ParquetWriterTest, AFileOfNoRowsIsReadable) {
    write_all(std::vector<TradeTick>{});
    const auto table = table_of(path);
    EXPECT_EQ(table->num_rows(), 0);
    EXPECT_EQ(table->num_columns(), 7);
}

TEST_F(ParquetWriterTest, AWriterLetGoClosesItsFile) {
    {
        auto writer = ParquetWriter<TradeTick>::create(path);
        ASSERT_TRUE(writer);
        ASSERT_TRUE(writer->write(trade(670005, AggressorSide::Buyer, "t-1", 1ms)));
    }
    EXPECT_EQ(read_trades().size(), 1u);
}

TEST_F(ParquetWriterTest, AFileThatCannotBeOpenedIsSaid) {
    const auto writer = ParquetWriter<TradeTick>::create(path / "no" / "such" / "directory.parquet");
    ASSERT_FALSE(writer);
    EXPECT_EQ(writer.error().errc, StoreErrc::open_failed);
}

TEST_F(ParquetWriterTest, BarsAreWrittenWithTheirType) {
    const auto type = *BarType::from("BTCUSDT-LINEAR.BYBIT-1-MINUTE-LAST-EXTERNAL");
    write_all(std::vector{*Bar::from(type, Price<>(670000, 1), Price<>(670500, 1), Price<>(669800, 1), Price<>(670100, 1), Quantity<>(12345, 3), 60'000ms, 60'010ms)});

    const auto table = table_of(path);
    ASSERT_EQ(table->num_columns(), 8);
    EXPECT_EQ(std::static_pointer_cast<arrow::StringArray>(table->GetColumnByName("bar_type")->chunk(0))->GetView(0), "BTCUSDT-LINEAR.BYBIT-1-MINUTE-LAST-EXTERNAL");
    EXPECT_EQ(decimal_at(*table, "high", 0), (std::pair<std::string, std::int32_t>{"670500", 1}));
    EXPECT_EQ(decimal_at(*table, "volume", 0), (std::pair<std::string, std::int32_t>{"12345", 3}));
}

namespace {
    // A book of BTC at its precisions: `deltas`, a snapshot or an update numbered `sequence`.
    OrderBookDeltas book(std::vector<OrderBookDelta> deltas, const bool snapshot, const std::uint64_t sequence, const std::chrono::milliseconds at) {
        return *OrderBookDeltas::from(BTC, 1, 3, std::move(deltas), snapshot, sequence, at, at + 1ms);
    }

    // The books written to `path` by a BookWriter, as BookReader reads them by its default columns.
    std::vector<OrderBookDeltas> read_books(const std::filesystem::path& path) {
        store::BookColumns columns;
        columns.price_precision = 1;
        columns.size_precision = 3;
        auto reader = store::BookReader::open(path, columns);
        EXPECT_TRUE(reader) << reader.error().detail;
        std::vector<OrderBookDeltas> books;
        while (reader) {
            auto next = reader->next();
            if (!next) {
                EXPECT_FALSE(reader->error()) << reader->error()->detail;
                break;
            }
            books.push_back(std::move(*next));
        }
        return books;
    }
}

TEST_F(ParquetWriterTest, BooksAreReadBackByTheBookReaderALevelARow) {
    auto writer = store::BookWriter::create(path, 1, 3);
    ASSERT_TRUE(writer) << writer.error().detail;
    // A snapshot of two bids and an ask; a bid resized and the ask gone; a level added.
    const std::vector books{
        book({OrderBookDelta::add(BookSide::Bid, Price<>(649990, 1), Quantity<>(1500, 3)), OrderBookDelta::add(BookSide::Bid, Price<>(649980, 1), Quantity<>(200, 3)),
              OrderBookDelta::add(BookSide::Ask, Price<>(650000, 1), Quantity<>(700, 3))},
             true, 10, 1000ms),
        book({OrderBookDelta::update(BookSide::Bid, Price<>(649990, 1), Quantity<>(1200, 3)), OrderBookDelta::remove(BookSide::Ask, Price<>(650000, 1))}, false, 11, 1005ms),
        book({OrderBookDelta::add(BookSide::Ask, Price<>(650010, 1), Quantity<>(300, 3))}, false, 12, 1005ms),
    };
    for (const OrderBookDeltas& written: books) {
        const auto taken = writer->write(written);
        ASSERT_TRUE(taken) << taken.error().detail;
    }
    EXPECT_EQ(writer->rows(), 6u);
    EXPECT_EQ(writer->updates(), 3u);
    ASSERT_TRUE(writer->close());

    const auto read = read_books(path);
    ASSERT_EQ(read.size(), 3u) << "two updates of one time are told apart by their numbers";
    EXPECT_TRUE(read[0].is_snapshot());
    EXPECT_EQ(read[0].sequence(), 10u);
    EXPECT_EQ(read[0].instrument_id(), BTC);
    ASSERT_EQ(read[0].deltas().size(), 3u);
    EXPECT_EQ(read[0].deltas()[1].price(), Price<>(649980, 1));
    EXPECT_EQ(read[0].deltas()[2].side(), BookSide::Ask);
    EXPECT_EQ(read[0].ts_venue(), 1000ms);
    EXPECT_EQ(read[0].ts_local(), 1001ms);
    EXPECT_FALSE(read[1].is_snapshot());
    ASSERT_EQ(read[1].deltas().size(), 2u);
    EXPECT_EQ(read[1].deltas()[0].size(), Quantity<>(1200, 3));
    EXPECT_EQ(read[1].deltas()[1].size(), Quantity<>(0, 3)) << "a level that went is one of no size";
    EXPECT_EQ(read[2].sequence(), 12u);

    // Replayed, the book is the one recorded.
    OrderBook recorded(BTC, 1, 3);
    OrderBook replayed(BTC, 1, 3);
    for (std::size_t i = 0; i < books.size(); ++i) {
        ASSERT_TRUE(recorded.apply(books[i]));
        ASSERT_TRUE(replayed.apply(read[i]));
    }
    EXPECT_EQ(replayed.best_bid(), recorded.best_bid());
    EXPECT_EQ(replayed.best_ask(), recorded.best_ask());
    EXPECT_EQ(replayed.best_ask()->price, Price<>(650010, 1));
}

TEST_F(ParquetWriterTest, ABooksNumbersAreWholeNumbersOfTheirOwn) {
    constexpr std::uint64_t LARGE = std::uint64_t{1} << 62;
    auto writer = store::BookWriter::create(path, 1, 3);
    ASSERT_TRUE(writer) << writer.error().detail;
    ASSERT_TRUE(writer->write(book({OrderBookDelta::add(BookSide::Bid, Price<>(649990, 1), Quantity<>(1500, 3))}, true, LARGE, 1000ms)));
    ASSERT_TRUE(writer->write(book({OrderBookDelta::update(BookSide::Bid, Price<>(649990, 1), Quantity<>(1400, 3))}, false, LARGE + 1, 1001ms)));
    ASSERT_TRUE(writer->close());

    // An INT64 column, by differences, read back by BookReader as the numbers they were.
    const auto table = table_of(path);
    EXPECT_TRUE(table->schema()->GetFieldByName("sequence")->type()->Equals(arrow::int64()));
    const auto read = read_books(path);
    ASSERT_EQ(read.size(), 2u);
    EXPECT_EQ(read[0].sequence(), LARGE);
    EXPECT_EQ(read[1].sequence(), LARGE + 1);
}

TEST_F(ParquetWriterTest, AWholeNumberBeyondAnInt64FailsItsRow) {
    auto writer = store::BookWriter::create(path, 1, 3);
    ASSERT_TRUE(writer) << writer.error().detail;
    const auto beyond = writer->write(book({OrderBookDelta::add(BookSide::Bid, Price<>(649990, 1), Quantity<>(1500, 3))}, true, std::numeric_limits<std::uint64_t>::max(), 1000ms));
    ASSERT_FALSE(beyond);
    EXPECT_EQ(beyond.error().errc, StoreErrc::invalid_value);
    EXPECT_EQ(beyond.error().detail, "sequence, row 0: beyond what an INT64 holds");
}

TEST_F(ParquetWriterTest, ABookNoRowsCanSayIsRefusedAndOneOfNoChangeIsNotWritten) {
    auto writer = store::BookWriter::create(path, 1, 3);
    ASSERT_TRUE(writer) << writer.error().detail;
    const auto level = OrderBookDelta::add(BookSide::Bid, Price<>(649990, 1), Quantity<>(1500, 3));

    const auto other_precisions = writer->write(*OrderBookDeltas::from(BTC, 2, 3, {OrderBookDelta::add(BookSide::Bid, Price<>(6499900, 2), Quantity<>(1, 3))}, true, 1, 1ms, 1ms));
    ASSERT_FALSE(other_precisions);
    EXPECT_EQ(other_precisions.error().errc, StoreErrc::invalid_value);
    const auto clearing = writer->write(book({OrderBookDelta::clear(), level}, false, 2, 2ms));
    ASSERT_FALSE(clearing);
    EXPECT_EQ(clearing.error().errc, StoreErrc::invalid_value);
    const auto empty = writer->write(book({}, true, 3, 3ms));
    ASSERT_FALSE(empty);
    EXPECT_EQ(empty.error().errc, StoreErrc::invalid_value);

    // A snapshot's clear is what it is anyway; an update of no levels changes nothing.
    ASSERT_TRUE(writer->write(book({OrderBookDelta::clear(), level}, true, 4, 4ms)));
    ASSERT_TRUE(writer->write(book({}, false, 5, 5ms)));
    EXPECT_EQ(writer->rows(), 1u);
    EXPECT_EQ(writer->updates(), 1u);
    ASSERT_TRUE(writer->close());
    EXPECT_EQ(read_books(path).size(), 1u);
}
