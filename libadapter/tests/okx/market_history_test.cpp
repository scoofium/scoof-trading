#include <gtest/gtest.h>

#include <chrono>
#include <format>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "data/DataEngine.h"
#include "okx/Endpoints.h"
#include "okx/MarketFeed.h"
#include "okx/OkxDataClient.h"
#include "okx/okx_test_data.h"

namespace {
    namespace api = scoof::okx;
    namespace data = scoof::adapter::okx::test;
    using scoof::Bar;
    using scoof::Price;
    using scoof::Quantity;
    using scoof::QuoteTick;
    using scoof::TradeTick;
    using scoof::adapter::FetchHandler;
    using scoof::adapter::HistoryErrc;
    using scoof::adapter::HistoryOutcome;
    using scoof::adapter::okx::MarketFeed;
    using scoof::adapter::okx::MarketFeedConfig;
    using scoof::https::HttpsResponse;
    using scoof::https::HttpsResult;
    using namespace std::chrono_literals;

    constexpr auto NOW = 42ms;
    constexpr std::string_view BARS = "BTC-USDT-SWAP.OKX-1-MINUTE-LAST-EXTERNAL";
    constexpr std::string_view SWAP = "BTC-USDT-SWAP";
    constexpr auto MINUTE = std::chrono::milliseconds(60'000);

    // `count` one-minute candles, newest first from `newest`, closing at 100.0 plus their index
    // from the newest; the newest still open when `open`.
    std::string candles(const std::chrono::milliseconds newest, const int count, const bool open = false) {
        std::string list;
        for (int i = 0; i < count; ++i) {
            list += std::format(R"({}["{}","100.0","9999.0","99.0","{}.0","10","0.1","10","{}"])", i == 0 ? "" : ",", (newest - i * MINUTE).count(), 100 + i,
                                i == 0 && open ? "0" : "1");
        }
        return std::format(R"({{"code":"0","msg":"","data":[{}]}})", list);
    }

    std::string trade(const std::string& id, const std::chrono::milliseconds time, const std::string& size) {
        return std::format(R"({{"instId":"BTC-USDT-SWAP","side":"buy","sz":"{}","px":"65000.1","source":"0","tradeId":"{}","ts":"{}"}})", size, id, time.count());
    }

    HttpsResult ok(std::string body) {
        return HttpsResponse{.status = 200, .body = std::move(body)};
    }

    class OkxMarketHistoryTest: public testing::Test {
    protected:
        OkxMarketHistoryTest() {
            responses[api::instruments_target(api::InstType::Swap)] = ok(std::string(data::SWAP_INSTRUMENTS));
        }

        scoof::adapter::RestFetch fetch() {
            return [this](std::string target, FetchHandler handler) {
                targets.push_back(target);
                const auto it = responses.find(target);
                handler(it != responses.end() ? it->second : ok("unexpected target " + target));
            };
        }

        MarketFeedConfig config() const {
            MarketFeedConfig out;
            out.inst_types = {api::InstType::Swap};
            out.clock = [] { return NOW; };
            return out;
        }

        MarketFeed& make() {
            feed.emplace(context, fetch(), instruments, currencies, sizes, config(), scoof::adapter::okx::MarketFeedCallbacks{});
            return *feed;
        }

        template<typename T>
        static auto into(std::optional<HistoryOutcome<T>>& out) {
            return [&out](HistoryOutcome<T> outcome) { out = std::move(outcome); };
        }

        std::map<std::string, HttpsResult> responses;
        std::vector<std::string> targets;
        scoof::io::IOContext context;
        scoof::Instruments instruments;
        scoof::Currencies currencies;
        scoof::adapter::okx::ContractSizes sizes;
        std::optional<MarketFeed> feed;
    };
}

TEST_F(OkxMarketHistoryTest, BarsComeOldestFirstWithoutTheOpenCandle) {
    constexpr auto newest = 1'700'000'040'000ms;
    responses[api::candles_target(SWAP, "1m", std::nullopt, std::nullopt, 300)] = ok(candles(newest, 3, true));
    auto& market = make();
    std::optional<HistoryOutcome<Bar>> outcome;
    ASSERT_TRUE(market.request_bars(BARS, {}, into(outcome)));
    EXPECT_FALSE(outcome) << "answered before the instruments were loaded";

    market.start();
    ASSERT_TRUE(outcome);
    ASSERT_TRUE(*outcome) << (*outcome).error().detail;
    const auto& bars = **outcome;
    ASSERT_EQ(bars.size(), 2u);
    EXPECT_EQ(bars[0].close(), Price<>(1020, 1));
    EXPECT_EQ(bars[0].ts_event(), newest - MINUTE);
    EXPECT_EQ(bars[1].ts_event(), newest);
    EXPECT_EQ(bars[1].volume(), Quantity<>(100, 3)); // 0.1 BTC
    EXPECT_EQ(bars[1].ts_init(), NOW);
}

TEST_F(OkxMarketHistoryTest, ALimitPagesUntilItIsMet) {
    constexpr auto newest = 1'700'000'040'000ms;
    // The newest is open, so the first page has 2 bars of 3; the next asks, older than the
    // oldest, for the one missing.
    responses[api::candles_target(SWAP, "1m", std::nullopt, std::nullopt, 3)] = ok(candles(newest, 3, true));
    const auto second = api::candles_target(SWAP, "1m", newest - 2 * MINUTE, std::nullopt, 1);
    responses[second] = ok(candles(newest - 3 * MINUTE, 1));
    auto& market = make();
    market.start();
    std::optional<HistoryOutcome<Bar>> outcome;
    ASSERT_TRUE(market.request_bars(BARS, {.limit = 3}, into(outcome)));
    ASSERT_TRUE(outcome && *outcome) << (outcome ? (*outcome).error().detail : "no answer");
    EXPECT_EQ(targets.back(), second);
    ASSERT_EQ((*outcome)->size(), 3u);
    EXPECT_EQ((**outcome)[0].ts_event(), newest - 2 * MINUTE);
}

TEST_F(OkxMarketHistoryTest, PastTheRecentCandlesTheOlderOnesFollow) {
    constexpr auto start = 1'600'000'000'000ms;
    constexpr auto end = 1'700'000'000'000ms;
    // A short page of recent candles, then the older ones, then nothing more.
    const auto recent = api::candles_target(SWAP, "1m", end + 1ms, start - 1ms, 300);
    responses[recent] = ok(candles(end, 2));
    const auto older = api::history_candles_target(SWAP, "1m", end - MINUTE, start - 1ms, 100);
    responses[older] = ok(candles(end - 2 * MINUTE, 100));
    const auto oldest = api::history_candles_target(SWAP, "1m", end - 101 * MINUTE, start - 1ms, 100);
    responses[oldest] = ok(candles(end - 102 * MINUTE, 3));
    auto& market = make();
    market.start();

    std::optional<HistoryOutcome<Bar>> outcome;
    ASSERT_TRUE(market.request_bars(BARS, {.start = start, .end = end}, into(outcome)));
    ASSERT_TRUE(outcome && *outcome) << (outcome ? (*outcome).error().detail : "no answer");
    EXPECT_EQ(targets, (std::vector<std::string>{api::instruments_target(api::InstType::Swap), recent, older, oldest}));
    const auto& bars = **outcome;
    ASSERT_EQ(bars.size(), 105u);
    for (std::size_t i = 1; i < bars.size(); ++i) {
        ASSERT_EQ(bars[i].ts_event() - bars[i - 1].ts_event(), MINUTE) << "at " << i;
    }
    EXPECT_EQ(bars.back().ts_event(), end + MINUTE);
}

TEST_F(OkxMarketHistoryTest, TradesComeOldestFirstWithinTheRange) {
    responses[api::trades_target(SWAP, 500)] =
        ok(R"({"code":"0","msg":"","data":[)" + trade("c", 3000ms, "3") + "," + trade("b", 2000ms, "2") + "," + trade("a", 1000ms, "1") + "]}");
    auto& market = make();
    market.start();

    std::optional<HistoryOutcome<TradeTick>> all;
    ASSERT_TRUE(market.request_trades("BTC-USDT-SWAP.OKX", {}, into(all)));
    ASSERT_TRUE(all && *all);
    ASSERT_EQ((*all)->size(), 3u);
    EXPECT_EQ((**all)[0].trade_id(), "a");
    EXPECT_EQ((**all)[2].size(), Quantity<>(30, 3)); // 3 contracts of 0.01 BTC

    std::optional<HistoryOutcome<TradeTick>> some;
    ASSERT_TRUE(market.request_trades("BTC-USDT-SWAP.OKX", {.start = 1500ms, .limit = 1}, into(some)));
    ASSERT_TRUE(some && *some);
    ASSERT_EQ((*some)->size(), 1u);
    EXPECT_EQ((**some)[0].trade_id(), "c");
}

TEST_F(OkxMarketHistoryTest, FailuresSayWhy) {
    const auto target = api::candles_target(SWAP, "1m", std::nullopt, std::nullopt, 300);
    auto& market = make();
    market.start();
    const auto errc = [&](const HttpsResult& response) {
        responses[target] = response;
        std::optional<HistoryOutcome<Bar>> outcome;
        EXPECT_TRUE(market.request_bars(BARS, {}, into(outcome)));
        return outcome && !*outcome ? std::optional((*outcome).error().errc) : std::nullopt;
    };
    EXPECT_EQ(errc(HttpsResponse{.status = 403, .body = "blocked"}), HistoryErrc::http_error);
    EXPECT_EQ(errc(ok("not json")), HistoryErrc::invalid_response);
    EXPECT_EQ(errc(ok(R"({"code":"51001","msg":"Instrument ID does not exist","data":[]})")), HistoryErrc::rejected);

    std::optional<HistoryOutcome<TradeTick>> unknown;
    ASSERT_TRUE(market.request_trades("ETH-USDT-SWAP.OKX", {}, into(unknown)));
    ASSERT_TRUE(unknown && !*unknown);
    EXPECT_EQ((*unknown).error().errc, HistoryErrc::unknown_instrument);
    EXPECT_FALSE(market.request_bars("BTC-USDT-SWAP.OKX-1-WEEK-LAST-EXTERNAL", {}, [](HistoryOutcome<Bar>) {}));
}

TEST_F(OkxMarketHistoryTest, TheDataClientAnswersTheEnginesRequests) {
    using Engine = scoof::DataEngine<QuoteTick, TradeTick, Bar>;
    constexpr auto newest = 1'700'000'040'000ms;
    responses[api::candles_target(SWAP, "1m", std::nullopt, std::nullopt, 300)] = ok(candles(newest, 2));
    Engine::Bus bus;
    Engine engine(bus);
    ASSERT_TRUE(engine.register_client(
        std::make_unique<scoof::adapter::okx::OkxDataClient<QuoteTick, TradeTick, Bar>>(context, fetch(), instruments, currencies, sizes, config())));
    ASSERT_TRUE(engine.start());

    std::vector<Engine::Data> bars;
    ASSERT_TRUE(engine.request({.type = Engine::DataType::of<Bar>(), .key = scoof::CString<>(BARS), .venue = scoof::CString<>("OKX")},
                               [&](Engine::RequestId, const std::span<const Engine::Data> data) { bars.assign(data.begin(), data.end()); }));
    ASSERT_EQ(bars.size(), 2u);
    EXPECT_EQ(std::get<Bar>(bars[0]).ts_event(), newest);

    std::optional<std::size_t> quotes;
    ASSERT_TRUE(engine.request({.type = Engine::DataType::of<QuoteTick>(), .key = scoof::CString<>("BTC-USDT-SWAP.OKX"), .venue = scoof::CString<>("OKX")},
                               [&](Engine::RequestId, const std::span<const Engine::Data> data) { quotes = data.size(); }));
    EXPECT_EQ(quotes, 0u);
}
