#include <gtest/gtest.h>

#include <chrono>
#include <format>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "adapter/binance/feed/MarketFeed.h"
#include "adapter/binance/protocol/Endpoints.h"
#include "adapter/common/history/HistoryErrc.h"
#include "support/binance_test_data.h"

namespace {
    using scoof::Bar;
    using scoof::Price;
    using scoof::TradeTick;
    using scoof::adapter::FetchHandler;
    using scoof::adapter::HistoryErrc;
    using scoof::adapter::HistoryOutcome;
    using scoof::adapter::HistoryQuery;
    using scoof::adapter::binance::MarketFeed;
    using scoof::adapter::binance::MarketFeedConfig;
    using scoof::adapter::test::BINANCE_EXCHANGE_INFO;
    using scoof::https::HttpsResponse;
    using scoof::https::HttpsResult;
    using namespace std::chrono_literals;

    constexpr auto MINUTE = std::chrono::milliseconds(60'000);
    constexpr auto NOW = std::chrono::milliseconds(1'796'204'400'000); // the clock's every reading, a whole minute
    constexpr std::string_view BARS = "BTCUSDT-LINEAR.BINANCE-1-MINUTE-LAST-EXTERNAL";

    // `count` one-minute klines, oldest first from `oldest`, closing at 100.0 plus their index.
    std::string klines(const std::chrono::milliseconds oldest, const int count) {
        std::string list;
        for (int i = 0; i < count; ++i) {
            const auto start = oldest + i * MINUTE;
            list += std::format(R"({}[{},"100.0","9999.0","99.0","{}.0","1.500",{},"150.0",10,"0.7","70.0","0"])", i == 0 ? "" : ",", start.count(),
                                100 + i, (start + MINUTE - 1ms).count());
        }
        return "[" + list + "]";
    }

    std::string trade(const unsigned id, const std::chrono::milliseconds time) {
        return std::format(R"({{"a":{},"p":"86000.10","q":"0.002","nq":"0.002","f":1,"l":2,"T":{},"m":false}})", id, time.count());
    }

    HttpsResult ok(std::string body) {
        return HttpsResponse{.status = 200, .body = std::move(body)};
    }

    class BinanceMarketHistoryTest: public testing::Test {
    protected:
        BinanceMarketHistoryTest() {
            responses[std::string(scoof::binance::EXCHANGE_INFO_TARGET)] = ok(std::string(BINANCE_EXCHANGE_INFO));
        }

        MarketFeed& make() {
            MarketFeedConfig config;
            config.clock = [] { return NOW; };
            feed.emplace(context, [this](std::string target, FetchHandler handler) {
                targets.push_back(target);
                const auto found = responses.find(target);
                handler(found != responses.end() ? found->second : ok("unexpected target " + target));
            }, instruments, currencies, std::move(config), scoof::adapter::binance::MarketFeedCallbacks{});
            feed->start(); // loads the instruments, answered at once
            EXPECT_TRUE(feed->ready());
            return *feed;
        }

        template<typename T>
        HistoryOutcome<T> outcome_of(std::optional<HistoryOutcome<T>>& outcome) {
            EXPECT_TRUE(outcome);
            return std::move(*outcome);
        }

        scoof::io::IOContext context;
        scoof::Instruments instruments;
        scoof::Currencies currencies;
        std::map<std::string, HttpsResult> responses;
        std::vector<std::string> targets;
        std::optional<MarketFeed> feed;
    };
}

TEST_F(BinanceMarketHistoryTest, TheLatestBarsWithoutTheOneStillOpen) {
    responses["/fapi/v1/klines?symbol=BTCUSDT&interval=1m&limit=1500"] = ok(klines(NOW - 2 * MINUTE, 3)); // the last opened now
    auto& market = make();
    std::optional<HistoryOutcome<Bar>> outcome;
    ASSERT_TRUE(market.request_bars(BARS, {}, [&](HistoryOutcome<Bar> bars) { outcome = std::move(bars); }));
    const auto bars = outcome_of(outcome);
    ASSERT_TRUE(bars);
    ASSERT_EQ(bars->size(), 2u);
    EXPECT_EQ(bars->front().close(), Price(1000, 1));
    EXPECT_EQ(bars->back().close(), Price(1010, 1));
    EXPECT_EQ(bars->back().ts_venue(), NOW); // closed the millisecond after its end
    EXPECT_EQ(bars->back().ts_local(), NOW);
}

TEST_F(BinanceMarketHistoryTest, PagesBackwardsFromTheEnd) {
    // 1600 wanted: a full page of 1500 up to now, then 100 before it.
    const auto first_oldest = NOW - 1500 * MINUTE;
    responses["/fapi/v1/klines?symbol=BTCUSDT&interval=1m&limit=1500"] = ok(klines(first_oldest, 1500));
    responses[std::format("/fapi/v1/klines?symbol=BTCUSDT&interval=1m&endTime={}&limit=100", (first_oldest - 1ms).count())] =
        ok(klines(first_oldest - 100 * MINUTE, 100));
    auto& market = make();
    std::optional<HistoryOutcome<Bar>> outcome;
    ASSERT_TRUE(market.request_bars(BARS, {.limit = 1600}, [&](HistoryOutcome<Bar> bars) { outcome = std::move(bars); }));
    const auto bars = outcome_of(outcome);
    ASSERT_TRUE(bars) << bars.error().detail;
    ASSERT_EQ(bars->size(), 1600u);
    EXPECT_EQ(bars->front().ts_venue(), first_oldest - 99 * MINUTE);
    EXPECT_EQ(bars->back().ts_venue(), NOW);
    for (std::size_t i = 1; i < bars->size(); ++i) {
        ASSERT_EQ((*bars)[i].ts_venue().since_epoch() - (*bars)[i - 1].ts_venue().since_epoch(), MINUTE);
    }
}

TEST_F(BinanceMarketHistoryTest, ARangeIsAskedForByItsEndAndCutAtItsStart) {
    const auto end = NOW - 10 * MINUTE;
    responses[std::format("/fapi/v1/klines?symbol=BTCUSDT&interval=1m&endTime={}&limit=1500", end.count())] = ok(klines(end - 4 * MINUTE, 5));
    auto& market = make();
    std::optional<HistoryOutcome<Bar>> outcome;
    const HistoryQuery query{.start = end - 2 * MINUTE, .end = end};
    ASSERT_TRUE(market.request_bars(BARS, query, [&](HistoryOutcome<Bar> bars) { outcome = std::move(bars); }));
    const auto bars = outcome_of(outcome);
    ASSERT_TRUE(bars);
    EXPECT_EQ(bars->size(), 3u); // those opening from the start on
}

TEST_F(BinanceMarketHistoryTest, ARefusalEndsTheRequest) {
    responses["/fapi/v1/klines?symbol=BTCUSDT&interval=1m&limit=1500"] = ok(R"({"code":-1121,"msg":"Invalid symbol."})");
    auto& market = make();
    std::optional<HistoryOutcome<Bar>> outcome;
    ASSERT_TRUE(market.request_bars(BARS, {}, [&](HistoryOutcome<Bar> bars) { outcome = std::move(bars); }));
    const auto bars = outcome_of(outcome);
    ASSERT_FALSE(bars);
    EXPECT_EQ(bars.error().errc, HistoryErrc::rejected);
    EXPECT_EQ(bars.error().detail, "code -1121: Invalid symbol.");
}

TEST_F(BinanceMarketHistoryTest, TradesArePickedFromTheLatest) {
    responses["/fapi/v1/aggTrades?symbol=BTCUSDT&limit=1000"] = ok("[" + trade(1, NOW - 3s) + "," + trade(2, NOW - 2s) + "," + trade(3, NOW - 1s) + "]");
    auto& market = make();
    std::optional<HistoryOutcome<TradeTick>> outcome;
    ASSERT_TRUE(market.request_trades("BTCUSDT-LINEAR.BINANCE", {.start = NOW - 2s}, [&](HistoryOutcome<TradeTick> trades) { outcome = std::move(trades); }));
    const auto trades = outcome_of(outcome);
    ASSERT_TRUE(trades);
    ASSERT_EQ(trades->size(), 2u);
    EXPECT_EQ(trades->front().trade_id(), "2");
    EXPECT_EQ(trades->front().aggressor(), scoof::AggressorSide::Buyer);
}

TEST_F(BinanceMarketHistoryTest, AnInstrumentNotListedIsUnknown) {
    auto& market = make();
    std::optional<HistoryOutcome<TradeTick>> outcome;
    ASSERT_TRUE(market.request_trades("ETHUSDT-LINEAR.BINANCE", {}, [&](HistoryOutcome<TradeTick> trades) { outcome = std::move(trades); }));
    const auto trades = outcome_of(outcome);
    ASSERT_FALSE(trades);
    EXPECT_EQ(trades.error().errc, HistoryErrc::unknown_instrument);
    EXPECT_TRUE(targets.size() == 1u) << "nothing fetched for it";
}
