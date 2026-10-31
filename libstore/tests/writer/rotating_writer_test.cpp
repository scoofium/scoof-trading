// Tests for RotatingWriter and RotatingBookWriter: a file each period, named by it, never left
// looking whole when it is not, each readable on its own.

#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <format>
#include <random>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "model/book/BookSide.h"
#include "model/book/OrderBook.h"
#include "model/book/OrderBookDelta.h"
#include "model/book/OrderBookDeltas.h"
#include "model/domain/InstrumentId.h"
#include "model/domain/Price.h"
#include "model/domain/Quantity.h"
#include "model/domain/Rate.h"
#include "model/funding/FundingRate.h"
#include "model/instrument/InstrumentSpec.h"
#include "model/tick/TradeTick.h"
#include "store/BookReader.h"
#include "store/FundingReader.h"
#include "store/TradeReader.h"
#include "store/writer/InstrumentScales.h"
#include "store/writer/RotatingBookWriter.h"
#include "store/writer/RotatingWriter.h"

namespace {
    using namespace std::chrono_literals;
    using namespace scoof;
    using store::RotatingBookWriter;
    using store::RotatingWriter;
    using store::RotationOptions;
    using store::StoreErrc;

    const InstrumentId SOL = *InstrumentId::from("SOLUSDT-LINEAR.BYBIT");
    const InstrumentSpec SPEC = *InstrumentSpec::from(SOL, Price<>(1, 3), Quantity<>(1, 1), Quantity<>(1, 1)); // prices at 0.001, sizes at 0.1

    // 2026-10-07 at `time` past midnight, UTC, in milliseconds since the epoch.
    std::chrono::milliseconds on_7th(const std::chrono::milliseconds time) {
        return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::sys_days{std::chrono::year(2026) / 10 / 7}.time_since_epoch()) + time;
    }

    TradeTick trade(const std::int64_t price, const std::string_view id, const std::chrono::milliseconds received) {
        return *TradeTick::from(SOL, Price<>(price, 3), Quantity<>(15, 1), AggressorSide::Buyer, id, received - 2ms, received);
    }

    OrderBookDeltas book(std::vector<OrderBookDelta> deltas, const bool snapshot, const std::uint64_t sequence, const std::chrono::milliseconds received) {
        return *OrderBookDeltas::from(SOL, 3, 1, std::move(deltas), snapshot, sequence, received - 2ms, received);
    }

    template<typename Reader, typename Columns>
    auto read_all(const std::filesystem::path& path, const Columns& columns) {
        auto reader = Reader::open(path, columns);
        EXPECT_TRUE(reader) << reader.error().detail;
        std::vector<std::remove_cvref_t<decltype(*reader->next())>> out;
        while (reader) {
            auto next = reader->next();
            if (!next) {
                EXPECT_FALSE(reader->error()) << reader->error()->detail;
                break;
            }
            out.push_back(std::move(*next));
        }
        return out;
    }

    std::vector<TradeTick> read_trades(const std::filesystem::path& path) {
        store::TradeColumns columns;
        columns.price_precision = 3;
        columns.size_precision = 1;
        return read_all<store::TradeReader>(path, columns);
    }

    std::vector<OrderBookDeltas> read_books(const std::filesystem::path& path) {
        store::BookColumns columns;
        columns.price_precision = 3;
        columns.size_precision = 1;
        return read_all<store::BookReader>(path, columns);
    }

    class RotatingWriterTest: public testing::Test {
    protected:
        void TearDown() override {
            std::filesystem::remove_all(directory);
        }

        RotationOptions rotation(const std::string_view name = "SOLUSDT_trades", const std::chrono::minutes period = 1h) const {
            return {.directory = directory, .name = std::string(name), .period = period};
        }

        // The names of the files in `directory`, in order.
        std::vector<std::string> names() const {
            std::vector<std::string> out;
            for (const auto& entry: std::filesystem::directory_iterator(directory)) {
                out.push_back(entry.path().filename().string());
            }
            std::ranges::sort(out);
            return out;
        }

        // Not made yet: the writer makes it.
        std::filesystem::path directory = std::filesystem::temp_directory_path() / std::format("libstore_rotating_{:08x}", std::random_device{}()) / "SOLUSDT";
    };
}

TEST_F(RotatingWriterTest, ItemsGoToAFileEachPeriodOfTheirReceiptNamedByIt) {
    auto writer = RotatingWriter<TradeTick>::create(rotation(), {.scales = store::instrument_scales<TradeTick>(SPEC)});
    ASSERT_TRUE(writer) << writer.error().detail;
    EXPECT_TRUE(writer->files().path().empty()) << "no file before the first item";
    ASSERT_TRUE(writer->write(trade(142500, "1", on_7th(30min))));
    ASSERT_TRUE(writer->write(trade(142510, "2", on_7th(59min + 59999ms))));
    ASSERT_TRUE(writer->write(trade(142490, "3", on_7th(1h + 10min))));
    EXPECT_EQ(writer->files().files(), 1u) << "the hour before closed as the next began";
    ASSERT_TRUE(writer->close());
    EXPECT_EQ(writer->rows(), 3u);
    EXPECT_EQ(writer->files().files(), 2u);

    EXPECT_EQ(names(), (std::vector<std::string>{"SOLUSDT_trades_20261007_00.parquet", "SOLUSDT_trades_20261007_01.parquet"}));
    const auto first = read_trades(directory / "SOLUSDT_trades_20261007_00.parquet");
    ASSERT_EQ(first.size(), 2u);
    EXPECT_EQ(first[1].trade_id(), "2");
    const auto second = read_trades(directory / "SOLUSDT_trades_20261007_01.parquet");
    ASSERT_EQ(second.size(), 1u);
    EXPECT_EQ(second[0].price(), Price<>(142490, 3));
}

TEST_F(RotatingWriterTest, AFileBeingWrittenIsAPartUntilClosed) {
    auto writer = RotatingWriter<TradeTick>::create(rotation());
    ASSERT_TRUE(writer) << writer.error().detail;
    ASSERT_TRUE(writer->write(trade(142500, "1", on_7th(5min))));
    EXPECT_EQ(writer->files().path(), directory / "SOLUSDT_trades_20261007_00.parquet");
    EXPECT_EQ(names(), std::vector<std::string>{"SOLUSDT_trades_20261007_00.parquet.part"}) << "what a crash would leave: never read as whole";

    ASSERT_TRUE(writer->close());
    EXPECT_EQ(names(), std::vector<std::string>{"SOLUSDT_trades_20261007_00.parquet"});
    EXPECT_TRUE(writer->files().path().empty());
}

TEST_F(RotatingWriterTest, AFileOfAnEarlierRunIsKept) {
    for (int run = 0; run < 3; ++run) {
        auto writer = RotatingWriter<TradeTick>::create(rotation());
        ASSERT_TRUE(writer) << writer.error().detail;
        ASSERT_TRUE(writer->write(trade(142500, std::to_string(run), on_7th(5min + std::chrono::minutes(run)))));
        if (run < 2) {
            ASSERT_TRUE(writer->close());
        } // the last left to its destructor, which closes it too
    }
    EXPECT_EQ(names(), (std::vector<std::string>{"SOLUSDT_trades_20261007_00-1.parquet", "SOLUSDT_trades_20261007_00-2.parquet", "SOLUSDT_trades_20261007_00.parquet"}));
    EXPECT_EQ(read_trades(directory / "SOLUSDT_trades_20261007_00.parquet").front().trade_id(), "0");
    EXPECT_EQ(read_trades(directory / "SOLUSDT_trades_20261007_00-2.parquet").front().trade_id(), "2");
}

TEST_F(RotatingWriterTest, APeriodMustDivideADayAndOneUnderAnHourNamesTheMinute) {
    const auto odd = RotatingWriter<TradeTick>::create(rotation("SOLUSDT_trades", 7min));
    ASSERT_FALSE(odd);
    EXPECT_EQ(odd.error().errc, StoreErrc::invalid_value);
    EXPECT_FALSE(RotatingWriter<TradeTick>::create(rotation("SOLUSDT_trades", 0min)));

    auto writer = RotatingWriter<TradeTick>::create(rotation("SOLUSDT_trades", 15min));
    ASSERT_TRUE(writer) << writer.error().detail;
    ASSERT_TRUE(writer->write(trade(142500, "1", on_7th(1h + 44min))));
    ASSERT_TRUE(writer->close());
    EXPECT_EQ(names(), std::vector<std::string>{"SOLUSDT_trades_20261007_0130.parquet"});
}

TEST_F(RotatingWriterTest, ATimeBeforeThePeriodStaysInItsFile) {
    auto writer = RotatingWriter<TradeTick>::create(rotation());
    ASSERT_TRUE(writer) << writer.error().detail;
    ASSERT_TRUE(writer->write(trade(142500, "1", on_7th(1h + 1s))));
    // The clock stepped back: received earlier, by it, though the venue's time went on.
    ASSERT_TRUE(writer->write(*TradeTick::from(SOL, Price<>(142500, 3), Quantity<>(15, 1), AggressorSide::Buyer, "2", on_7th(1h + 2s), on_7th(59min))));
    ASSERT_TRUE(writer->close());
    EXPECT_EQ(names(), std::vector<std::string>{"SOLUSDT_trades_20261007_01.parquet"});
    EXPECT_EQ(read_trades(directory / "SOLUSDT_trades_20261007_01.parquet").size(), 2u);
}

TEST_F(RotatingWriterTest, TheInstrumentsScalesTakeFinerValuesThanTheFirstRowGroups) {
    // Without them, the first row group's coarser values would set the columns' scales.
    auto plain = RotatingWriter<FundingRate>::create(rotation("SOLUSDT_funding"), {.row_group_rows = 1});
    ASSERT_TRUE(plain) << plain.error().detail;
    ASSERT_TRUE(plain->write(FundingRate(SOL, Rate<>(1, 4), on_7th(8h), Price<>(142, 0), on_7th(1min), on_7th(1min))));
    const auto refused = plain->write(FundingRate(SOL, Rate<>(1875391284828, 16), on_7th(8h), Price<>(142500, 3), on_7th(2min), on_7th(2min)));
    ASSERT_FALSE(refused);
    EXPECT_EQ(refused.error().errc, StoreErrc::invalid_value);
    EXPECT_TRUE(plain->files().path().empty()) << "the file given up";
    std::filesystem::remove_all(directory);

    auto writer = RotatingWriter<FundingRate>::create(rotation("SOLUSDT_funding"), {.row_group_rows = 1, .scales = store::instrument_scales<FundingRate>(SPEC)});
    ASSERT_TRUE(writer) << writer.error().detail;
    ASSERT_TRUE(writer->write(FundingRate(SOL, Rate<>(1, 4), on_7th(8h), Price<>(142, 0), on_7th(1min), on_7th(1min))));
    const auto written = writer->write(FundingRate(SOL, Rate<>(1875391284828, 16), on_7th(8h), Price<>(142500, 3), on_7th(2min), on_7th(2min)));
    ASSERT_TRUE(written) << written.error().detail;
    ASSERT_TRUE(writer->close());

    store::FundingColumns columns;
    columns.rate_precision = 16;
    columns.price_precision = 3;
    const auto rates = read_all<store::FundingReader>(directory / "SOLUSDT_funding_20261007_00.parquet", columns);
    ASSERT_EQ(rates.size(), 2u);
    EXPECT_EQ(rates[0].rate(), Rate<>(1000000000000, 16));
    EXPECT_EQ(rates[1].rate(), Rate<>(1875391284828, 16));
    EXPECT_EQ(rates[1].mark_price(), Price<>(142500, 3));
}

TEST_F(RotatingWriterTest, EachFileOfBooksBeginsWithASnapshotAndReplaysOnItsOwn) {
    auto writer = RotatingBookWriter::create(rotation("SOLUSDT_orderbook"), SPEC);
    ASSERT_TRUE(writer) << writer.error().detail;
    const std::vector books{
        book({OrderBookDelta::add(BookSide::Bid, Price<>(142500, 3), Quantity<>(100, 1)), OrderBookDelta::add(BookSide::Ask, Price<>(142510, 3), Quantity<>(50, 1))}, true, 10, on_7th(59min)),
        book({OrderBookDelta::update(BookSide::Bid, Price<>(142500, 3), Quantity<>(80, 1))}, false, 11, on_7th(59min + 30s)),
        book({OrderBookDelta::add(BookSide::Ask, Price<>(142505, 3), Quantity<>(20, 1))}, false, 12, on_7th(1h + 1s)),
    };
    OrderBook recorded(SPEC);
    for (const OrderBookDeltas& update: books) {
        const auto written = writer->write(update);
        ASSERT_TRUE(written) << written.error().detail;
        ASSERT_TRUE(recorded.apply(update));
    }
    ASSERT_TRUE(writer->close());
    EXPECT_EQ(writer->updates(), 4u) << "the three, and the snapshot the second hour began with";

    const auto second = read_books(directory / "SOLUSDT_orderbook_20261007_01.parquet");
    ASSERT_EQ(second.size(), 2u);
    EXPECT_TRUE(second[0].is_snapshot());
    EXPECT_EQ(second[0].sequence(), 11u) << "the book as of the update before";
    EXPECT_EQ(second[0].ts_init(), on_7th(1h + 1s));
    EXPECT_EQ(second[1].sequence(), 12u);

    OrderBook replayed(SPEC);
    for (const OrderBookDeltas& update: second) {
        ASSERT_TRUE(replayed.apply(update));
    }
    EXPECT_EQ(replayed.best_bid(), recorded.best_bid());
    EXPECT_EQ(replayed.best_ask(), recorded.best_ask());
    EXPECT_EQ(replayed.levels(BookSide::Ask), 2u);
}

TEST_F(RotatingWriterTest, ABookFileGivenUpIsKeptAsItsPartAndTheNextIsAnotherOfThePeriod) {
    auto writer = RotatingBookWriter::create(rotation("SOLUSDT_orderbook"), SPEC);
    ASSERT_TRUE(writer) << writer.error().detail;
    ASSERT_TRUE(writer->write(book({OrderBookDelta::add(BookSide::Bid, Price<>(142500, 3), Quantity<>(100, 1))}, true, 10, on_7th(1min))));

    // Of other precisions than the file's: refused, and the file with it; the book kept refuses
    // it too, so is not known until the next snapshot, and the next file cannot begin with one.
    const auto coarse = *OrderBookDeltas::from(SOL, 2, 1, {OrderBookDelta::add(BookSide::Ask, Price<>(14251, 2), Quantity<>(50, 1))}, false, 11, on_7th(2min), on_7th(2min));
    ASSERT_FALSE(writer->write(coarse));
    ASSERT_TRUE(writer->write(book({OrderBookDelta::add(BookSide::Ask, Price<>(142510, 3), Quantity<>(50, 1))}, false, 12, on_7th(3min))));
    ASSERT_TRUE(writer->close());

    EXPECT_EQ(names(), (std::vector<std::string>{"SOLUSDT_orderbook_20261007_00-1.parquet", "SOLUSDT_orderbook_20261007_00.parquet.part"}));
    const auto after = read_books(directory / "SOLUSDT_orderbook_20261007_00-1.parquet");
    ASSERT_EQ(after.size(), 1u);
    EXPECT_FALSE(after[0].is_snapshot());
    EXPECT_EQ(after[0].sequence(), 12u);
}

TEST_F(RotatingWriterTest, BooksBeforeTheirFirstSnapshotHaveNoneToBeginAFile) {
    auto writer = RotatingBookWriter::create(rotation("SOLUSDT_orderbook"), SPEC);
    ASSERT_TRUE(writer) << writer.error().detail;
    ASSERT_TRUE(writer->write(book({OrderBookDelta::add(BookSide::Bid, Price<>(142500, 3), Quantity<>(100, 1))}, false, 10, on_7th(59min))));
    ASSERT_TRUE(writer->write(book({OrderBookDelta::add(BookSide::Ask, Price<>(142510, 3), Quantity<>(50, 1))}, false, 11, on_7th(1h))));
    ASSERT_TRUE(writer->close());
    EXPECT_EQ(writer->updates(), 2u);
    const auto second = read_books(directory / "SOLUSDT_orderbook_20261007_01.parquet");
    ASSERT_EQ(second.size(), 1u);
    EXPECT_FALSE(second[0].is_snapshot());
}
