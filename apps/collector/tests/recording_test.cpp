// Tests for run_recording(): a feed run into a MarketCollector, on a feed of the test's own.

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <expected>
#include <filesystem>
#include <format>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "adapter/common/feed/FeedData.h"
#include "adapter/common/feed/FeedOutage.h"
#include "adapter/common/feed/FeedSubscription.h"
#include "adapter/common/feed/MarketFeedCallbacks.h"
#include "adapter/common/feed/MarketFeedStats.h"
#include "collector/CollectorErrc.h"
#include "collector/CollectorError.h"
#include "collector/MarketCollector.h"
#include "collector/MarketTap.h"
#include "collector/Recording.h"
#include "connect/io/IOContext.h"
#include "model/instrument/Instruments.h"
#include "model/liquidation/Liquidation.h"
#include "output/report/RecordingReporter.h"
#include "output/report/ReportLevel.h"
#include "support/collector_test_support.h"

namespace {
    using namespace std::chrono_literals;
    using namespace scoof;
    using adapter::FeedData;
    using collector::MarketCollector;
    using collector::RecordingPlan;
    using namespace collector::test;

    struct LoadError final {
        std::string detail;
    };

    // A feed ready a few polls after start(), which gives a trade, received now, of each
    // instrument whose trades are subscribed to, and refuses the books of `refused`.
    class FakeFeed final {
    public:
        FakeFeed(const io::IOContext& context, adapter::MarketFeedCallbacks<LoadError> callbacks):
            _context(context),
            _callbacks(std::move(callbacks)) {}

        void start() {
            _started = true;
        }

        void stop() {
            _started = false;
        }

        bool ready() const {
            return _started && ++_polls > 2;
        }

        const adapter::MarketFeedStats& stats() const {
            return _stats;
        }

        bool subscribe_trades(const std::string_view id) {
            subscribed.emplace(FeedData::Trades, id);
            _context.post([this, instrument = *InstrumentId::from(id)] {
                const auto now = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch());
                ++_stats.trades;
                _callbacks.on_trade(trade(instrument, 142500, "1", now));
            });
            return true;
        }

        bool subscribe_quotes(const std::string_view id) {
            subscribed.emplace(FeedData::Quotes, id);
            return true;
        }

        bool subscribe_book(const std::string_view id) {
            if (id == refused) {
                return false;
            }
            subscribed.emplace(FeedData::Book, id);
            return true;
        }

        bool subscribe_funding(const std::string_view id) {
            subscribed.emplace(FeedData::Funding, id);
            return true;
        }

        // Gives one liquidation, a long of 1.5 at 142.25.
        bool subscribe_liquidations(const std::string_view id) {
            subscribed.emplace(FeedData::Liquidations, id);
            _context.post([this, instrument = *InstrumentId::from(id)] {
                const auto now = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch());
                ++_stats.liquidations;
                _callbacks.on_liquidation(*Liquidation::from(instrument, PositionSide::Long, Price(142250, 3), Quantity(15, 1), now, now));
            });
            return true;
        }

        std::set<std::pair<FeedData, std::string>> subscribed;
        std::string refused;

    private:
        const io::IOContext& _context;
        adapter::MarketFeedCallbacks<LoadError> _callbacks;
        adapter::MarketFeedStats _stats;
        bool _started = false;
        mutable int _polls = 0;
    };

    static_assert(collector::RecordableFeed<FakeFeed>);

    class RecordingTest: public testing::Test {
    protected:
        RecordingTest() {
            instruments.add(sol_perpetual());
            instruments.add(btc_pair());
        }

        void TearDown() override {
            std::filesystem::remove_all(directory);
        }

        RecordingPlan plan(std::vector<std::string> ids, std::vector<FeedData> data) const {
            return RecordingPlan{.instruments = std::move(ids), .data = std::move(data), .duration = 1s, .ready_poll = 1ms};
        }

        std::filesystem::path directory = temp_directory("collector_recording");
        Instruments instruments;
        output::RecordingReporter reporter;

        [[nodiscard]]
        std::vector<std::string> infos() const {
            return reporter.lines(output::ReportLevel::info);
        }

        [[nodiscard]]
        std::vector<std::string> errors() const {
            return reporter.lines(output::ReportLevel::error);
        }
    };

    bool said(const std::vector<std::string>& lines, const std::string_view part) {
        return std::ranges::any_of(lines, [&](const std::string& line) { return line.contains(part); });
    }
}

TEST_F(RecordingTest, SubscribesOnceReadyAndWritesWhatComesUntilStopped) {
    const io::IOContext context;
    MarketCollector market({.directory = directory});
    FakeFeed feed(context, collector::recording_callbacks<LoadError>(market, reporter));
    const auto code = collector::run_recording(context, feed, instruments, market, plan({"SOLUSDT-LINEAR.BYBIT", "BTCUSDT-SPOT.BYBIT"}, {FeedData::Trades, FeedData::Funding}), reporter);
    EXPECT_EQ(code, 0) << (errors().empty() ? "" : errors().front());
    EXPECT_TRUE(errors().empty());

    // Funding of the perpetual alone: a pair has none.
    EXPECT_EQ(feed.subscribed, (std::set<std::pair<FeedData, std::string>>{
                                   {FeedData::Trades, "SOLUSDT-LINEAR.BYBIT"}, {FeedData::Funding, "SOLUSDT-LINEAR.BYBIT"}, {FeedData::Trades, "BTCUSDT-SPOT.BYBIT"}}));
    EXPECT_TRUE(said(infos(), "BTCUSDT-SPOT.BYBIT: no funding"));
    EXPECT_TRUE(said(infos(), "2 trades"));

    EXPECT_EQ(market.stats().written, 2u);
    for (const auto& id: {SOL, BTC_SPOT}) {
        const auto files = file_names(market.directory_of(id));
        ASSERT_EQ(files.size(), 1u);
        EXPECT_TRUE(files[0].starts_with(std::format("{}_trades_", id.symbol()))) << files[0];
        EXPECT_TRUE(files[0].ends_with(".parquet")) << files[0];
    }
}

TEST_F(RecordingTest, LiquidationsAreRecordedOfContractsAlone) {
    const io::IOContext context;
    MarketCollector market({.directory = directory});
    FakeFeed feed(context, collector::recording_callbacks<LoadError>(market, reporter));
    const auto code = collector::run_recording(context, feed, instruments, market, plan({"SOLUSDT-LINEAR.BYBIT", "BTCUSDT-SPOT.BYBIT"}, {FeedData::Liquidations}), reporter);
    EXPECT_EQ(code, 0) << (errors().empty() ? "" : errors().front());

    EXPECT_EQ(feed.subscribed, (std::set<std::pair<FeedData, std::string>>{{FeedData::Liquidations, "SOLUSDT-LINEAR.BYBIT"}}));
    EXPECT_TRUE(said(infos(), "BTCUSDT-SPOT.BYBIT: no liquidations, as it is not a contract"));
    EXPECT_TRUE(said(infos(), "1 liquidations received"));
    EXPECT_EQ(market.stats().written, 1u);
    const auto files = file_names(market.directory_of(SOL));
    ASSERT_EQ(files.size(), 1u);
    EXPECT_TRUE(files[0].starts_with("SOLUSDT-LINEAR_liquidations_")) << files[0];
}

TEST_F(RecordingTest, FailsForAnInstrumentTheVenueDoesNotList) {
    const io::IOContext context;
    MarketCollector market({.directory = directory});
    FakeFeed feed(context, collector::recording_callbacks<LoadError>(market, reporter));
    const auto code = collector::run_recording(context, feed, instruments, market, plan({"SOLUSDT-LINEAR.BYBIT", "NOSUCH-LINEAR.BYBIT"}, {FeedData::Trades}), reporter);
    EXPECT_EQ(code, 1);
    EXPECT_TRUE(said(errors(), "NOSUCH-LINEAR.BYBIT: the venue lists no such instrument"));
    EXPECT_TRUE(feed.subscribed.empty());
}

TEST_F(RecordingTest, FailsForDataTheFeedDoesNotGive) {
    const io::IOContext context;
    MarketCollector market({.directory = directory});
    FakeFeed feed(context, collector::recording_callbacks<LoadError>(market, reporter));
    feed.refused = "SOLUSDT-LINEAR.BYBIT";
    const auto code = collector::run_recording(context, feed, instruments, market, plan({"SOLUSDT-LINEAR.BYBIT"}, {FeedData::Book}), reporter);
    EXPECT_EQ(code, 1);
    EXPECT_TRUE(said(errors(), "book of SOLUSDT-LINEAR.BYBIT: the feed does not give it"));
}

TEST_F(RecordingTest, SavesEachInstrumentsListBesideItsRecordingOnceLoaded) {
    const io::IOContext context;
    MarketCollector market({.directory = directory});
    FakeFeed feed(context, collector::recording_callbacks<LoadError>(market, reporter));
    std::vector<std::pair<std::string, std::filesystem::path>> saved;
    const collector::SaveInstruments save = [&](const InstrumentId& instrument, const std::filesystem::path& to) -> std::expected<void, collector::CollectorError> {
        saved.emplace_back(instrument.value(), to);
        if (instrument == BTC_SPOT) {
            return std::unexpected(collector::CollectorError{collector::CollectorErrc::not_recordable, "not fetched"});
        }
        return {};
    };
    const auto code = collector::run_recording(context, feed, instruments, market, plan({"SOLUSDT-LINEAR.BYBIT", "BTCUSDT-SPOT.BYBIT"}, {FeedData::Trades}), reporter, save);
    // One that cannot be saved is told, and the recording goes on.
    EXPECT_EQ(code, 0);
    EXPECT_EQ(saved, (std::vector<std::pair<std::string, std::filesystem::path>>{{"SOLUSDT-LINEAR.BYBIT", market.directory_of(SOL)},
                                                                                 {"BTCUSDT-SPOT.BYBIT", market.directory_of(BTC_SPOT)}}));
    EXPECT_TRUE(said(errors(), "BTCUSDT-SPOT.BYBIT: its instrument is not saved with the recording, so a backtest needs it given: not fetched"));
    EXPECT_EQ(market.stats().written, 2u);
}

TEST_F(RecordingTest, WhatTheFeedLosesIsSaid) {
    MarketCollector market({.directory = directory});
    const auto callbacks = collector::recording_callbacks<LoadError>(market, reporter);
    const std::vector<adapter::FeedSubscription> lost(3);
    callbacks.on_disconnected(adapter::FeedOutage{.stream = "linear", .since = 1'000ms, .until = std::nullopt, .subscriptions = lost});
    callbacks.on_reconnected(adapter::FeedOutage{.stream = "linear", .since = 1'000ms, .until = 4'500ms, .subscriptions = lost});
    callbacks.on_refused("orderbook.50.SOLUSDT");
    callbacks.on_instrument_error(LoadError{"timed out"});

    EXPECT_TRUE(said(errors(), "stream linear lost at 1000 ms: its 3 subscriptions record nothing until it is back"));
    EXPECT_TRUE(said(infos(), "stream linear back at 4500 ms: 3500 ms missing from its recordings"));
    EXPECT_TRUE(said(errors(), "the venue has no orderbook.50.SOLUSDT: not recorded"));
    EXPECT_TRUE(said(errors(), "loading the instruments failed, trying again: timed out"));
}

namespace {
    // A tap that counts what it is handed, of each type.
    class CountingTap final: public collector::MarketTap {
    public:
        void take(const TradeTick&) override {
            ++trades;
        }
        void take(const QuoteTick&) override {
            ++quotes;
        }
        void take(const OrderBookDeltas&) override {
            ++books;
        }
        void take(const FundingRate&) override {
            ++funding;
        }
        void take(const Liquidation&) override {
            ++liquidations;
        }

        int trades = 0;
        int quotes = 0;
        int books = 0;
        int funding = 0;
        int liquidations = 0;
    };
}

TEST_F(RecordingTest, ATapIsHandedWhatIsRecordedToo) {
    const io::IOContext context;
    MarketCollector market({.directory = directory});
    CountingTap tap;
    FakeFeed feed(context, collector::recording_callbacks<LoadError>(market, reporter, &tap));
    const auto code = collector::run_recording(context, feed, instruments, market, plan({"SOLUSDT-LINEAR.BYBIT", "BTCUSDT-SPOT.BYBIT"}, {FeedData::Trades}), reporter);
    EXPECT_EQ(code, 0) << (errors().empty() ? "" : errors().front());
    EXPECT_EQ(market.stats().written, 2u);
    EXPECT_EQ(tap.trades, 2);
    EXPECT_EQ(tap.quotes + tap.books + tap.funding + tap.liquidations, 0);
}
