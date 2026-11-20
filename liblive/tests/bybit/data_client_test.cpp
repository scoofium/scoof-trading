#include <gtest/gtest.h>

#include <chrono>
#include <cstddef>
#include <format>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include "WsTestServer.h"
#include "adapter/bybit/protocol/Endpoints.h"
#include "engine/data/DataEngine.h"
#include "live/bybit/BybitDataClient.h"
#include "model/book/OrderBook.h"
#include "support/adapter_test_utils.h"

namespace {
    namespace api = scoof::bybit;
    using scoof::Bar;
    using scoof::FundingRate;
    using scoof::OrderBookDeltas;
    using scoof::Price;
    using scoof::QuoteTick;
    using scoof::TradeTick;
    using scoof::adapter::FetchHandler;
    using scoof::adapter::bybit::MarketFeedConfig;
    using scoof::adapter::test::run_until;
    using scoof::https::HttpsResponse;
    using scoof::https::HttpsResult;
    using scoof::live::bybit::BybitDataClient;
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

    constexpr std::string_view BOOK = R"({"topic":"orderbook.1.BTCUSDT","type":"snapshot","ts":1672304484978,
        "data":{"s":"BTCUSDT","b":[["16493.5","0.006"]],"a":[["16611.0","0.029"]],"u":18521288,"seq":7961638724},"cts":1672304484976})";

    constexpr std::string_view DEPTH_SNAPSHOT = R"({"topic":"orderbook.50.BTCUSDT","type":"snapshot","ts":1672304484978,
        "data":{"s":"BTCUSDT","b":[["16493.5","0.006"],["16493.0","0.100"]],"a":[["16611.0","0.029"]],"u":100,"seq":7961638724},"cts":1672304484976})";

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

    HttpsResult ok(std::string body) {
        return HttpsResponse{.status = 200, .body = std::move(body)};
    }

    // An engine of each test's own data, its client Bybit's, whose streams are a server here
    // and whose REST answers are `responses`.
    class BybitDataClientTest: public testing::Test {
    protected:
        static void SetUpTestSuite() {
            certificate = scoof::test::make_localhost_certificate();
        }

        BybitDataClientTest() {
            responses[api::instruments_info_target(api::Category::Linear)] = ok(std::string(INSTRUMENTS));
        }

        MarketFeedConfig config() {
            MarketFeedConfig out;
            out.categories = {api::Category::Linear};
            out.endpoint = [this](const api::Category category) {
                return scoof::ws::WSEndpoint{.host = "localhost", .port = server.port(), .target = api::public_stream_path(category)};
            };
            out.stream.ws.ca_certificates = certificate.cert_pem;
            out.stream.backoff = {.initial = 20ms, .jitter = 0.0};
            out.instrument_retry = {.initial = 20ms, .jitter = 0.0};
            out.clock = [] { return NOW; };
            return out;
        }

        // Answers each target from `responses`, at once.
        scoof::adapter::RestFetch fetch() {
            return [this](const std::string target, FetchHandler handler) {
                const auto it = responses.find(target);
                handler(it != responses.end() ? it->second : ok("unexpected target " + target));
            };
        }

        template<typename... Ts>
        std::unique_ptr<BybitDataClient<Ts...>> client() {
            return std::make_unique<BybitDataClient<Ts...>>(context, fetch(), instruments, currencies, config());
        }

        static inline scoof::test::Certificate certificate;
        scoof::test::WsTestServer server{certificate};
        std::map<std::string, HttpsResult> responses;
        scoof::io::IOContext context;
        scoof::Instruments instruments;
        scoof::Currencies currencies;
    };
}

// An engine of quotes only takes the client too.
static_assert(std::is_base_of_v<scoof::DataClient<QuoteTick>, BybitDataClient<QuoteTick>>);

// The engine's view: subscriptions go through it, and the data comes back into its cache.
TEST_F(BybitDataClientTest, FeedsTheEngine) {
    using Engine = scoof::DataEngine<QuoteTick, TradeTick, Bar>;
    Engine::Bus bus;
    Engine engine(bus);
    ASSERT_TRUE(engine.register_client(client<QuoteTick, TradeTick, Bar>()));
    ASSERT_TRUE(engine.start());
    const scoof::CString<> key(BTCUSDT);
    ASSERT_TRUE(engine.execute(Engine::Subscribe{.type = Engine::DataType::of<QuoteTick>(), .key = key, .venue = scoof::CString<>("BYBIT")}));

    ASSERT_TRUE(run_until(context, [&] { return !server.received_on(0).empty(); }));
    EXPECT_EQ(server.received_on(0).front(), R"({"req_id":"1","op":"subscribe","args":["orderbook.1.BTCUSDT"]})");
    server.send(std::string(BOOK));
    ASSERT_TRUE(run_until(context, [&] { return engine.last<QuoteTick>(key.view()) != nullptr; }));
    EXPECT_EQ(engine.last<QuoteTick>(key.view())->ask(), Price(1661100, 2));
    ASSERT_TRUE(engine.stop());
}

TEST_F(BybitDataClientTest, FeedsFundingRatesToTheEngine) {
    using Engine = scoof::DataEngine<QuoteTick, FundingRate>;
    Engine::Bus bus;
    Engine engine(bus);
    ASSERT_TRUE(engine.register_client(client<QuoteTick, FundingRate>()));
    ASSERT_TRUE(engine.start());
    const scoof::CString<> key(BTCUSDT);
    ASSERT_TRUE(engine.execute(Engine::Subscribe{.type = Engine::DataType::of<FundingRate>(), .key = key, .venue = scoof::CString<>("BYBIT")}));

    ASSERT_TRUE(run_until(context, [&] { return !server.received_on(0).empty(); }));
    EXPECT_EQ(server.received_on(0).front(), R"({"req_id":"1","op":"subscribe","args":["tickers.BTCUSDT"]})");
    server.send(R"({"topic":"tickers.BTCUSDT","type":"snapshot","data":{"symbol":"BTCUSDT","markPrice":"17217.30",
        "nextFundingTime":"1673280000000","fundingRate":"-0.000212"},"cs":1,"ts":1673272861686})");
    ASSERT_TRUE(run_until(context, [&] { return engine.last<FundingRate>(key.view()) != nullptr; }));
    EXPECT_EQ(engine.last<FundingRate>(key.view())->rate(), scoof::Rate(-212, 6));
    ASSERT_TRUE(engine.stop());
}

TEST_F(BybitDataClientTest, FeedsBooksToTheEngine) {
    using Engine = scoof::DataEngine<QuoteTick, OrderBookDeltas>;
    Engine::Bus bus;
    Engine engine(bus);
    ASSERT_TRUE(engine.register_client(client<QuoteTick, OrderBookDeltas>()));
    ASSERT_TRUE(engine.start());
    const scoof::CString<> key(BTCUSDT);
    ASSERT_TRUE(engine.execute(Engine::Subscribe{.type = Engine::DataType::of<OrderBookDeltas>(), .key = key, .venue = scoof::CString<>("BYBIT")}));

    ASSERT_TRUE(run_until(context, [&] { return !server.received_on(0).empty(); }));
    EXPECT_EQ(server.received_on(0).front(), R"({"req_id":"1","op":"subscribe","args":["orderbook.50.BTCUSDT"]})");
    server.send(std::string(DEPTH_SNAPSHOT));
    ASSERT_TRUE(run_until(context, [&] { return engine.last<OrderBookDeltas>(key.view()) != nullptr; }));
    EXPECT_EQ(engine.last<OrderBookDeltas>(key.view())->deltas().size(), 3u);
    ASSERT_TRUE(engine.stop());
}

TEST_F(BybitDataClientTest, AnswersTheEnginesRequests) {
    using Engine = scoof::DataEngine<QuoteTick, TradeTick, Bar>;
    constexpr auto newest = 1'700'000'040'000ms;
    responses[api::kline_target(api::Category::Linear, "BTCUSDT", api::KlineInterval::Minute1, std::nullopt, std::nullopt, 1000)] =
        ok(klines(newest, 2, newest + 2 * MINUTE));
    Engine::Bus bus;
    Engine engine(bus);
    ASSERT_TRUE(engine.register_client(client<QuoteTick, TradeTick, Bar>()));
    ASSERT_TRUE(engine.start());

    std::vector<Engine::Data> bars;
    bool answered = false;
    ASSERT_TRUE(engine.request({.type = Engine::DataType::of<Bar>(), .key = scoof::CString<>(BARS), .venue = scoof::CString<>("BYBIT")},
                               [&](Engine::RequestId, const std::span<const Engine::Data> data) {
                                   answered = true;
                                   bars.assign(data.begin(), data.end());
                               }));
    ASSERT_TRUE(answered);
    ASSERT_EQ(bars.size(), 2u);
    EXPECT_EQ(std::get<Bar>(bars[0]).ts_venue(), newest);
    EXPECT_EQ(std::get<Bar>(bars[1]).ts_venue(), newest + MINUTE);

    // Bybit keeps no quotes: answered at once, with nothing.
    std::optional<std::size_t> quotes;
    ASSERT_TRUE(engine.request({.type = Engine::DataType::of<QuoteTick>(), .key = scoof::CString<>(BTCUSDT), .venue = scoof::CString<>("BYBIT")},
                               [&](Engine::RequestId, const std::span<const Engine::Data> data) { quotes = data.size(); }));
    EXPECT_EQ(quotes, 0u);
    EXPECT_EQ(engine.pending_requests(), 0u);
}
