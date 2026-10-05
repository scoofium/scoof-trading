#include <gtest/gtest.h>

#include <chrono>
#include <format>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "bybit/BybitDataClient.h"
#include "bybit/Endpoints.h"
#include "bybit/MarketFeed.h"
#include "data/DataEngine.h"

namespace {
    namespace api = scoof::bybit;
    using scoof::Bar;
    using scoof::Price;
    using scoof::QuoteTick;
    using scoof::TradeTick;
    using scoof::adapter::FetchHandler;
    using scoof::adapter::bybit::HistoryErrc;
    using scoof::adapter::bybit::HistoryOutcome;
    using scoof::adapter::bybit::HistoryQuery;
    using scoof::adapter::bybit::MarketFeed;
    using scoof::adapter::bybit::MarketFeedConfig;
    using scoof::https::HttpsResponse;
    using scoof::https::HttpsResult;
    using namespace std::chrono_literals;

    constexpr auto NOW = 42ms; // the clock's every reading
    constexpr std::string_view BARS = "BTCUSDT-LINEAR.BYBIT-1-MINUTE-LAST-EXTERNAL";
    constexpr std::string_view BTCUSDT = "BTCUSDT-LINEAR.BYBIT";
    constexpr auto MINUTE = std::chrono::milliseconds(60'000);

    // BTCUSDT-LINEAR: prices at 0.10, sizes at 0.001.
    constexpr std::string_view INSTRUMENTS = R"({"retCode":0,"retMsg":"OK","result":{"category":"linear","list":[
        {"symbol":"BTCUSDT","contractType":"LinearPerpetual","status":"Trading","baseCoin":"BTC","quoteCoin":"USDT",
         "priceFilter":{"tickSize":"0.10"},"lotSizeFilter":{"maxOrderQty":"1190.000","minOrderQty":"0.001","qtyStep":"0.001"},
         "settleCoin":"USDT"}],"nextPageCursor":""},"time":1})";

    // `count` one-minute klines, newest first from `newest`, closing at 100.0 plus their index
    // from the newest, under a high above them all; Bybit's time is `server_time`.
    std::string klines(const std::chrono::milliseconds newest, const int count, const std::chrono::milliseconds server_time) {
        std::string list;
        for (int i = 0; i < count; ++i) {
            const auto start = newest - i * MINUTE;
            list += std::format(R"({}["{}","100.0","9999.0","99.0","{}.0","1.500","150"])", i == 0 ? "" : ",", start.count(), 100 + i);
        }
        return std::format(R"({{"retCode":0,"retMsg":"OK","result":{{"symbol":"BTCUSDT","category":"linear","list":[{}]}},"time":{}}})", list, server_time.count());
    }

    std::string trade(const std::string& id, const std::chrono::milliseconds time, const std::string& price) {
        return std::format(R"({{"execId":"{}","symbol":"BTCUSDT","price":"{}","size":"0.002","side":"Sell","time":"{}","isBlockTrade":false}})", id, price, time.count());
    }

    HttpsResult ok(std::string body) {
        return HttpsResponse{.status = 200, .body = std::move(body)};
    }

    class MarketHistoryTest: public testing::Test {
    protected:
        MarketHistoryTest() {
            responses[api::instruments_info_target(api::Category::Linear)] = ok(std::string(INSTRUMENTS));
        }

        // Answers each target from `responses`, at once or, while `hold` is set, on release();
        // records the targets asked for.
        scoof::adapter::RestFetch fetch() {
            return [this](std::string target, FetchHandler handler) {
                targets.push_back(target);
                if (hold) {
                    held.emplace_back(std::move(target), std::move(handler));
                    return;
                }
                answer(target, handler);
            };
        }

        void answer(const std::string& target, FetchHandler& handler) {
            const auto it = responses.find(target);
            handler(it != responses.end() ? it->second : ok("unexpected target " + target));
        }

        void release() {
            auto pending = std::move(held);
            held.clear();
            for (auto& [target, handler]: pending) {
                answer(target, handler);
            }
        }

        MarketFeedConfig config() const {
            MarketFeedConfig out;
            out.categories = {api::Category::Linear};
            out.clock = [] { return NOW; };
            return out;
        }

        MarketFeed& make() {
            feed.emplace(context, fetch(), instruments, currencies, config(), scoof::adapter::bybit::MarketFeedCallbacks{});
            return *feed;
        }

        // A `done` keeping what it is given in `out`.
        template<typename T>
        static auto into(std::optional<HistoryOutcome<T>>& out) {
            return [&out](HistoryOutcome<T> outcome) { out = std::move(outcome); };
        }

        std::map<std::string, HttpsResult> responses;
        std::vector<std::string> targets;
        bool hold = false;
        std::vector<std::pair<std::string, FetchHandler>> held;

        scoof::io::IOContext context;
        scoof::Instruments instruments;
        scoof::Currencies currencies;
        std::optional<MarketFeed> feed; // last, so it goes first
    };
}

TEST_F(MarketHistoryTest, BarsComeOldestFirstWithoutTheOpenKline) {
    // The newest kline started 30 s before Bybit's time: still open.
    constexpr auto newest = 1'700'000'040'000ms;
    responses[api::kline_target(api::Category::Linear, "BTCUSDT", api::KlineInterval::Minute1, std::nullopt, std::nullopt, 1000)] =
        ok(klines(newest, 3, newest + 30s));
    auto& market = make();

    std::optional<HistoryOutcome<Bar>> outcome;
    ASSERT_TRUE(market.request_bars(BARS, {}, into(outcome)));
    EXPECT_FALSE(outcome) << "answered before the instruments were loaded";
    EXPECT_EQ(targets.size(), 0u);

    market.start();
    ASSERT_TRUE(outcome);
    ASSERT_TRUE(*outcome) << (*outcome).error().detail;
    const auto& bars = **outcome;
    ASSERT_EQ(bars.size(), 2u);
    EXPECT_EQ(bars[0].close(), Price<>(10200, 2));
    EXPECT_EQ(bars[0].ts_event(), newest - MINUTE); // the oldest, closed a minute after it started
    EXPECT_EQ(bars[1].close(), Price<>(10100, 2));
    EXPECT_EQ(bars[1].ts_event(), newest);
    EXPECT_EQ(bars[1].ts_init(), NOW);
    EXPECT_EQ(bars[1].bar_type().to_string(), BARS);
}

TEST_F(MarketHistoryTest, ALimitPagesUntilItIsMet) {
    constexpr auto newest = 1'700'000'040'000ms;
    const auto first = api::kline_target(api::Category::Linear, "BTCUSDT", api::KlineInterval::Minute1, std::nullopt, std::nullopt, 3);
    // The newest is open, so the first page has 2 bars of 3; the next asks for the one missing.
    responses[first] = ok(klines(newest, 3, newest + 30s));
    const auto second = api::kline_target(api::Category::Linear, "BTCUSDT", api::KlineInterval::Minute1, std::nullopt, newest - 2 * MINUTE - 1ms, 1);
    responses[second] = ok(klines(newest - 3 * MINUTE, 1, newest + 30s));
    auto& market = make();
    market.start();

    std::optional<HistoryOutcome<Bar>> outcome;
    ASSERT_TRUE(market.request_bars(BARS, {.limit = 3}, into(outcome)));
    ASSERT_TRUE(outcome && *outcome);
    EXPECT_EQ(targets.back(), second);
    const auto& bars = **outcome;
    ASSERT_EQ(bars.size(), 3u);
    EXPECT_EQ(bars[0].ts_event(), newest - 2 * MINUTE);
    EXPECT_EQ(bars[1].ts_event(), newest - MINUTE);
    EXPECT_EQ(bars[2].ts_event(), newest);
}

TEST_F(MarketHistoryTest, ARangePagesBackToItsStart) {
    constexpr auto start = 1'600'000'000'000ms;
    constexpr auto end = 1'700'000'000'000ms;
    // A full page, then a short one: the start is reached.
    const auto first = api::kline_target(api::Category::Linear, "BTCUSDT", api::KlineInterval::Minute1, start, end, 1000);
    responses[first] = ok(klines(end, 1000, end + 1h));
    const auto oldest = end - 999 * MINUTE;
    const auto second = api::kline_target(api::Category::Linear, "BTCUSDT", api::KlineInterval::Minute1, start, oldest - 1ms, 1000);
    responses[second] = ok(klines(oldest - MINUTE, 5, end + 1h));
    auto& market = make();
    market.start();

    std::optional<HistoryOutcome<Bar>> outcome;
    ASSERT_TRUE(market.request_bars(BARS, {.start = start, .end = end}, into(outcome)));
    ASSERT_TRUE(outcome && *outcome) << (outcome ? (*outcome).error().detail : "no answer");
    EXPECT_EQ(targets.size(), 3u); // the instruments, and two pages
    const auto& bars = **outcome;
    ASSERT_EQ(bars.size(), 1005u);
    EXPECT_EQ(bars.front().ts_event(), oldest - 5 * MINUTE + MINUTE);
    EXPECT_EQ(bars.back().ts_event(), end + MINUTE);
    for (std::size_t i = 1; i < bars.size(); ++i) {
        ASSERT_LT(bars[i - 1].ts_event(), bars[i].ts_event()) << "at " << i;
    }
}

TEST_F(MarketHistoryTest, TradesComeOldestFirstWithinTheRange) {
    // Bybit lists the newest first.
    responses[api::recent_trade_target(api::Category::Linear, "BTCUSDT", 1000)] = ok(
        R"({"retCode":0,"retMsg":"OK","result":{"category":"linear","list":[)" + trade("c", 3000ms, "100.3") + "," + trade("b", 2000ms, "100.2") + ","
        + trade("a", 1000ms, "100.1") + R"(]},"time":5000})");
    auto& market = make();
    market.start();

    std::optional<HistoryOutcome<TradeTick>> all;
    ASSERT_TRUE(market.request_trades(BTCUSDT, {}, into(all)));
    ASSERT_TRUE(all && *all);
    ASSERT_EQ((*all)->size(), 3u);
    EXPECT_EQ((**all)[0].trade_id(), "a");
    EXPECT_EQ((**all)[2].trade_id(), "c");
    EXPECT_EQ((**all)[2].price(), Price<>(10030, 2));

    std::optional<HistoryOutcome<TradeTick>> some;
    ASSERT_TRUE(market.request_trades(BTCUSDT, {.start = 1500ms, .limit = 1}, into(some)));
    ASSERT_TRUE(some && *some);
    ASSERT_EQ((*some)->size(), 1u);
    EXPECT_EQ((**some)[0].trade_id(), "c"); // the newest of those from the start
}

TEST_F(MarketHistoryTest, KeysWithoutHistoryAreRefused) {
    auto& market = make();
    const auto refuse = [](HistoryOutcome<Bar>) { FAIL() << "called"; };
    EXPECT_FALSE(market.request_bars("BTCUSDT-LINEAR.BYBIT-1-MINUTE-BID-EXTERNAL", {}, refuse));   // klines are of traded prices
    EXPECT_FALSE(market.request_bars("BTCUSDT-LINEAR.BYBIT-1-MINUTE-LAST-INTERNAL", {}, refuse));  // the engine's own bars
    EXPECT_FALSE(market.request_bars("BTCUSDT-LINEAR.BYBIT-7-MINUTE-LAST-EXTERNAL", {}, refuse));  // no such interval
    EXPECT_FALSE(market.request_bars("BTCUSDT-LINEAR.BINANCE-1-MINUTE-LAST-EXTERNAL", {}, refuse)); // another venue
    EXPECT_FALSE(market.request_trades("BTC-27DEC24-80000-C-OPTION.BYBIT", {}, [](HistoryOutcome<TradeTick>) { FAIL() << "called"; }));
    EXPECT_FALSE(market.request_trades("not an id", {}, [](HistoryOutcome<TradeTick>) { FAIL() << "called"; }));
}

TEST_F(MarketHistoryTest, FailuresSayWhy) {
    const auto bars_target = api::kline_target(api::Category::Linear, "BTCUSDT", api::KlineInterval::Minute1, std::nullopt, std::nullopt, 1000);
    auto& market = make();
    market.start();
    const auto errc = [&](const HttpsResult& response) {
        responses[bars_target] = response;
        std::optional<HistoryOutcome<Bar>> outcome;
        EXPECT_TRUE(market.request_bars(BARS, {}, into(outcome)));
        return outcome && !*outcome ? std::optional((*outcome).error().errc) : std::nullopt;
    };
    EXPECT_EQ(errc(HttpsResponse{.status = 403, .body = "blocked"}), HistoryErrc::http_error);
    EXPECT_EQ(errc(ok("not json")), HistoryErrc::invalid_response);
    EXPECT_EQ(errc(ok(R"({"retCode":10001,"retMsg":"Invalid period!","result":{},"time":1})")), HistoryErrc::rejected);
    EXPECT_EQ(errc(std::unexpected(scoof::https::HttpsFailure{})), HistoryErrc::request_failed);

    std::optional<HistoryOutcome<TradeTick>> unknown;
    ASSERT_TRUE(market.request_trades("ETHUSDT-LINEAR.BYBIT", {}, into(unknown))); // a Bybit id, but not loaded
    ASSERT_TRUE(unknown && !*unknown);
    EXPECT_EQ((*unknown).error().errc, HistoryErrc::unknown_instrument);
}

TEST_F(MarketHistoryTest, ResetCancelsWhatIsWaitingOrFetching) {
    auto& market = make();
    std::optional<HistoryOutcome<Bar>> waiting;
    ASSERT_TRUE(market.request_bars(BARS, {}, into(waiting)));
    market.reset();
    ASSERT_TRUE(waiting && !*waiting);
    EXPECT_EQ((*waiting).error().errc, HistoryErrc::cancelled);

    market.start();
    hold = true;
    std::optional<HistoryOutcome<TradeTick>> fetching;
    ASSERT_TRUE(market.request_trades(BTCUSDT, {}, into(fetching)));
    market.reset();
    ASSERT_TRUE(fetching && !*fetching);
    EXPECT_EQ((*fetching).error().errc, HistoryErrc::cancelled);
    release(); // the late response finds nothing to answer
}

TEST_F(MarketHistoryTest, DestroyingTheFeedDropsWhatIsFetching) {
    auto& market = make();
    market.start();
    hold = true;
    bool called = false;
    ASSERT_TRUE(market.request_bars(BARS, {}, [&](HistoryOutcome<Bar>) { called = true; }));
    feed.reset();
    release();
    EXPECT_FALSE(called);
}

TEST_F(MarketHistoryTest, TheDataClientAnswersTheEnginesRequests) {
    using Engine = scoof::DataEngine<QuoteTick, TradeTick, Bar>;
    constexpr auto newest = 1'700'000'040'000ms;
    responses[api::kline_target(api::Category::Linear, "BTCUSDT", api::KlineInterval::Minute1, std::nullopt, std::nullopt, 1000)] =
        ok(klines(newest, 2, newest + 2 * MINUTE));
    Engine::Bus bus;
    Engine engine(bus);
    ASSERT_TRUE(engine.register_client(
        std::make_unique<scoof::adapter::bybit::BybitDataClient<QuoteTick, TradeTick, Bar>>(context, fetch(), instruments, currencies, config())));
    ASSERT_TRUE(engine.start());

    std::vector<Engine::Data> bars;
    bool answered = false;
    ASSERT_TRUE(engine.request({.type = Engine::DataType::of<Bar>(), .key = scoof::CString<>(BARS), .venue = scoof::CString<>("BYBIT")},
                               [&](Engine::RequestId, const std::span<const Engine::Data> data) {
                                   answered = true;
                                   for (const auto& item: data) {
                                       bars.push_back(item); // Bar cannot be assigned, so neither can Data
                                   }
                               }));
    ASSERT_TRUE(answered);
    ASSERT_EQ(bars.size(), 2u);
    EXPECT_EQ(std::get<Bar>(bars[0]).ts_event(), newest);
    EXPECT_EQ(std::get<Bar>(bars[1]).ts_event(), newest + MINUTE);

    // Bybit keeps no quotes: answered at once, with nothing.
    std::optional<std::size_t> quotes;
    ASSERT_TRUE(engine.request({.type = Engine::DataType::of<QuoteTick>(), .key = scoof::CString<>(BTCUSDT), .venue = scoof::CString<>("BYBIT")},
                               [&](Engine::RequestId, const std::span<const Engine::Data> data) { quotes = data.size(); }));
    EXPECT_EQ(quotes, 0u);
    EXPECT_EQ(engine.pending_requests(), 0u);
}
