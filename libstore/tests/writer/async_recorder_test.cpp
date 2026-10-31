// Tests for AsyncRecorder: items recorded on one thread, written to their files on its own.

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>

#include "model/book/BookSide.h"
#include "model/book/OrderBookDelta.h"
#include "model/book/OrderBookDeltas.h"
#include "model/domain/Price.h"
#include "model/domain/Quantity.h"
#include "model/domain/Rate.h"
#include "model/funding/FundingRate.h"
#include "model/tick/TradeTick.h"
#include "store/StoreErrc.h"
#include "store/writer/AsyncRecorder.h"
#include "store/writer/InstrumentScales.h"
#include "store/writer/RotatingBookWriter.h"
#include "store/writer/RotatingWriter.h"
#include "support/recordings.h"

namespace {
    using namespace std::chrono_literals;
    using namespace scoof;
    using store::AsyncRecorder;
    using store::RotatingBookWriter;
    using store::RotatingWriter;
    using store::RotationOptions;
    using store::StoreErrc;
    using store::test::book;
    using store::test::file_names;
    using store::test::on_7th;
    using store::test::read_books;
    using store::test::read_trades;
    using store::test::SOL;
    using store::test::SPEC;
    using store::test::temp_directory;
    using store::test::trade;

    using Recorder = AsyncRecorder<TradeTick, OrderBookDeltas, FundingRate>;

    class AsyncRecorderTest: public testing::Test {
    protected:
        void TearDown() override {
            std::filesystem::remove_all(directory.parent_path());
        }

        RotationOptions rotation(const std::string_view name) const {
            return {.directory = directory, .name = std::string(name)};
        }

        RotatingWriter<TradeTick> trades(const std::string_view name = "SOLUSDT_trades") const {
            return *RotatingWriter<TradeTick>::create(rotation(name), {.scales = store::instrument_scales<TradeTick>(SPEC)});
        }

        std::filesystem::path directory = temp_directory("libstore_async_recorder");
    };
}

TEST_F(AsyncRecorderTest, WritesWhatIsRecordedToEachWritersFiles) {
    Recorder recorder;
    const auto trade_sink = recorder.add<TradeTick>(trades());
    const auto book_sink = recorder.add<OrderBookDeltas>(*RotatingBookWriter::create(rotation("SOLUSDT_orderbook"), SPEC));
    ASSERT_TRUE(trade_sink && book_sink);
    recorder.start();

    EXPECT_TRUE(recorder.record(*trade_sink, trade(142500, "1", on_7th(59min))));
    EXPECT_TRUE(recorder.record(*book_sink, book({OrderBookDelta::add(BookSide::Bid, Price<>(142500, 3), Quantity<>(100, 1))}, true, 10, on_7th(59min))));
    EXPECT_TRUE(recorder.record(*trade_sink, trade(142510, "2", on_7th(1h + 1s))));
    EXPECT_TRUE(recorder.record(*book_sink, book({OrderBookDelta::add(BookSide::Ask, Price<>(142510, 3), Quantity<>(50, 1))}, false, 11, on_7th(1h + 1s))));
    ASSERT_TRUE(recorder.close());
    EXPECT_EQ(recorder.written(), 4u);
    EXPECT_EQ(recorder.dropped(), 0u);
    EXPECT_EQ(recorder.failed(), 0u);

    EXPECT_EQ(file_names(directory), (std::vector<std::string>{"SOLUSDT_orderbook_20261007_00.parquet", "SOLUSDT_orderbook_20261007_01.parquet",
                                                                 "SOLUSDT_trades_20261007_00.parquet", "SOLUSDT_trades_20261007_01.parquet"}));
    EXPECT_EQ(read_trades(directory / "SOLUSDT_trades_20261007_01.parquet").front().trade_id(), "2");
    const auto books = read_books(directory / "SOLUSDT_orderbook_20261007_01.parquet");
    ASSERT_EQ(books.size(), 2u);
    EXPECT_TRUE(books[0].is_snapshot()) << "the hour's file of books begun from the book";
}

TEST_F(AsyncRecorderTest, FlushWaitsForWhatWasRecordedWhichStaysInItsOpenFile) {
    Recorder recorder;
    const auto sink = recorder.add<TradeTick>(trades());
    recorder.start();
    for (int i = 0; i < 100; ++i) {
        ASSERT_TRUE(recorder.record(*sink, trade(142500 + i, std::to_string(i), on_7th(10min + std::chrono::milliseconds(i)))));
    }
    recorder.flush();
    EXPECT_EQ(recorder.written(), 100u);
    EXPECT_EQ(file_names(directory), std::vector<std::string>{"SOLUSDT_trades_20261007_00.parquet.part"});

    ASSERT_TRUE(recorder.close());
    EXPECT_EQ(read_trades(directory / "SOLUSDT_trades_20261007_00.parquet").size(), 100u);
}

TEST_F(AsyncRecorderTest, AFullQueueDropsAndCountsAndWhatWasQueuedBeforeStartIsWritten) {
    Recorder recorder({.capacity = 2});
    const auto sink = recorder.add<TradeTick>(trades());
    EXPECT_TRUE(recorder.record(*sink, trade(142500, "1", on_7th(1min))));
    EXPECT_TRUE(recorder.record(*sink, trade(142500, "2", on_7th(2min))));
    EXPECT_FALSE(recorder.record(*sink, trade(142500, "3", on_7th(3min))));
    EXPECT_EQ(recorder.dropped(), 1u);

    ASSERT_TRUE(recorder.close()); // never started: closing writes them all the same
    EXPECT_EQ(recorder.written(), 2u);
    EXPECT_FALSE(recorder.record(*sink, trade(142500, "4", on_7th(4min)))) << "nothing once closed";
    EXPECT_EQ(recorder.dropped(), 2u);
    EXPECT_EQ(read_trades(directory / "SOLUSDT_trades_20261007_00.parquet").size(), 2u);
}

TEST_F(AsyncRecorderTest, NoWriterIsAddedOnceStarted) {
    Recorder recorder;
    recorder.start();
    EXPECT_FALSE(recorder.add<TradeTick>(trades()));
}

TEST_F(AsyncRecorderTest, TheFileOfAPeriodEndedIsClosedWithoutAnItemOfTheNext) {
    std::atomic<std::chrono::milliseconds> clock{on_7th(30min)};
    Recorder recorder({.tick = 5ms, .linger = 1s, .clock = [&] { return clock.load(); }});
    const auto sink = recorder.add<TradeTick>(trades());
    recorder.start();
    ASSERT_TRUE(recorder.record(*sink, trade(142500, "1", on_7th(30min))));
    recorder.flush();

    clock = on_7th(1h + 500ms); // the hour over, but not by the linger
    std::this_thread::sleep_for(30ms);
    EXPECT_EQ(file_names(directory), std::vector<std::string>{"SOLUSDT_trades_20261007_00.parquet.part"});

    clock = on_7th(1h + 1s);
    const auto deadline = std::chrono::steady_clock::now() + 5s;
    while (file_names(directory) != std::vector<std::string>{"SOLUSDT_trades_20261007_00.parquet"} && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(5ms);
    }
    EXPECT_EQ(file_names(directory), std::vector<std::string>{"SOLUSDT_trades_20261007_00.parquet"});
    ASSERT_TRUE(recorder.close());
}

TEST_F(AsyncRecorderTest, WhatFailsIsKeptForTheCallerAndCounted) {
    Recorder recorder;
    // No scales: a rate finer than the first row group's fails its file.
    const auto sink = recorder.add<FundingRate>(*RotatingWriter<FundingRate>::create(rotation("SOLUSDT_funding"), {.row_group_rows = 1}));
    recorder.start();
    ASSERT_TRUE(recorder.record(*sink, FundingRate(SOL, Rate<>(1, 4), on_7th(8h), Price<>(142, 0), on_7th(1min), on_7th(1min))));
    ASSERT_TRUE(recorder.record(*sink, FundingRate(SOL, Rate<>(1875391284828, 16), on_7th(8h), Price<>(142500, 3), on_7th(2min), on_7th(2min))));
    recorder.flush();
    EXPECT_EQ(recorder.written(), 1u);
    EXPECT_EQ(recorder.failed(), 1u);
    const auto errors = recorder.take_errors();
    ASSERT_EQ(errors.size(), 1u);
    EXPECT_EQ(errors[0].errc, StoreErrc::invalid_value);
    EXPECT_TRUE(recorder.take_errors().empty()) << "taken";
    ASSERT_TRUE(recorder.close());
}

TEST_F(AsyncRecorderTest, ThreadsRecordAtOnce) {
    Recorder recorder;
    const auto first = recorder.add<TradeTick>(trades("SOLUSDT_trades_a"));
    const auto second = recorder.add<TradeTick>(trades("SOLUSDT_trades_b"));
    recorder.start();
    constexpr int EACH = 2000;
    const auto produce = [&](const Recorder::Sink<TradeTick> sink) {
        for (int i = 0; i < EACH; ++i) {
            EXPECT_TRUE(recorder.record(sink, trade(142500, std::to_string(i), on_7th(std::chrono::milliseconds(i)))));
        }
    };
    {
        std::jthread a(produce, *first);
        std::jthread b(produce, *second);
    }
    ASSERT_TRUE(recorder.close());
    EXPECT_EQ(recorder.written(), 2u * EACH);
    for (const std::string_view name: {"SOLUSDT_trades_a_20261007_00.parquet", "SOLUSDT_trades_b_20261007_00.parquet"}) {
        const auto read = read_trades(directory / name);
        ASSERT_EQ(read.size(), static_cast<std::size_t>(EACH));
        EXPECT_EQ(read.back().trade_id(), std::to_string(EACH - 1)) << "in the order recorded";
    }
}
