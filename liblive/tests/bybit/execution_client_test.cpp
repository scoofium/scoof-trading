// Tests for Bybit's signed REST requests and BybitExecutionClient, under a real ExecutionEngine:
// the test answers the client's REST requests itself, and plays Bybit's private stream from a
// local WebSocket server.

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <expected>
#include <format>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "WsTestServer.h"
#include "adapter/bybit/rest/SignedRest.h"
#include "engine/execution/ExecutionEngine.h"
#include "engine/time/ManualClock.h"
#include "live/bybit/BybitExecutionClient.h"
#include "live/bybit/QueryErrc.h"
#include "live/execution/OrderConversionErrc.h"
#include "model/instrument/CryptoPerpetual.h"
#include "model/instrument/CurrencyPair.h"
#include "protocol/bybit/Endpoints.h"
#include "protocol/bybit/trade/TradeRequests.h"
#include "support/adapter_test_utils.h"

namespace {
    namespace api = scoof::bybit;
    using scoof::ClientOrderId;
    using scoof::Order;
    using scoof::OrderEvent;
    using scoof::OrderParams;
    using scoof::OrderSide;
    using scoof::OrderStatus;
    using scoof::OrderType;
    using scoof::Price;
    using scoof::Quantity;
    using scoof::TimeInForce;
    using scoof::adapter::FetchHandler;
    using scoof::adapter::test::run_for;
    using scoof::adapter::test::run_until;
    using scoof::https::HttpMethod;
    using scoof::https::HttpsRequest;
    using scoof::live::OrderRequest;
    using scoof::live::OrderRequestFailure;
    using scoof::live::bybit::BybitExecutionClient;
    using namespace std::chrono_literals;

    constexpr auto NOW = 1'658'384'314'791ms;
    constexpr std::string_view LINEAR = "BTCUSDT-LINEAR.BYBIT"; // prices at 0.01, sizes at 0.001
    constexpr std::string_view SPOT = "BTCUSDT-SPOT.BYBIT";     // prices at 0.01, sizes at 0.000001
    constexpr std::string_view OWNER = "strategy";

    constexpr std::string_view AUTH_OK = R"({"success":true,"ret_msg":"","op":"auth","conn_id":"c1"})";

    std::string placed(const std::string_view order_link_id, const std::string_view order_id) {
        return std::format(R"({{"retCode":0,"retMsg":"OK","result":{{"orderId":"{}","orderLinkId":"{}"}},"retExtInfo":{{}},"time":1672211918471}})", order_id,
                           order_link_id);
    }

    std::string refused(const int code, const std::string_view message) {
        return std::format(R"({{"retCode":{},"retMsg":"{}","result":{{}},"retExtInfo":{{}},"time":1672211918471}})", code, message);
    }

    // A push of topic "order" of the linear order `order_link_id`, a limit buy of 0.010 at 65000.00.
    std::string order_push(const std::string_view order_link_id, const std::string_view status, const std::string_view cum_exec_qty = "0") {
        return std::format(R"({{"id":"1","topic":"order","creationTime":1,"data":[{{"symbol":"BTCUSDT","orderId":"venue-1","side":"Buy",)"
                           R"("orderType":"Limit","cancelType":"UNKNOWN","price":"65000.00","qty":"0.010","orderIv":"","timeInForce":"GTC",)"
                           R"("orderStatus":"{}","orderLinkId":"{}","lastPriceOnCreated":"","reduceOnly":false,"leavesQty":"","leavesValue":"",)"
                           R"("cumExecQty":"{}","cumExecValue":"","avgPrice":"","blockTradeId":"","positionIdx":0,"cumExecFee":"","closedPnl":"0",)"
                           R"("createdTime":"500","updatedTime":"1000","rejectReason":"EC_NoError","stopOrderType":"","tpslMode":"",)"
                           R"("triggerPrice":"","takeProfit":"","stopLoss":"","category":"linear","placeType":"","smpType":"None"}}]}})",
                           status, order_link_id, cum_exec_qty);
    }

    std::string execution_push(const std::string_view order_link_id, const std::string_view qty) {
        return std::format(R"({{"topic":"execution","creationTime":1,"data":[{{"category":"linear","symbol":"BTCUSDT","execFee":"0.143",)"
                           R"("execId":"trade-1","execPrice":"65000.00","execQty":"{}","execType":"Trade","isMaker":true,"orderId":"venue-1",)"
                           R"("orderLinkId":"{}","side":"Buy","execTime":"2000","seq":1}}]}})",
                           qty, order_link_id);
    }

    std::optional<std::string> header(const HttpsRequest& request, const std::string_view name) {
        for (const auto& [key, value]: request.headers) {
            if (key == name) {
                return value;
            }
        }
        return std::nullopt;
    }

    // Stands in for Bybit's REST host: keeps what it is sent, for the test to answer.
    struct FakeRest final {
        std::vector<HttpsRequest> requests;
        std::vector<FetchHandler> handlers;

        scoof::adapter::RestSend send() {
            return [this](HttpsRequest request, FetchHandler handler) {
                requests.push_back(std::move(request));
                handlers.push_back(std::move(handler));
            };
        }

        void answer(const std::size_t index, const std::string_view body, const unsigned status = 200) {
            handlers.at(index)(scoof::https::HttpsResponse{.status = status, .body = std::string(body)});
        }

        void lose(const std::size_t index) {
            handlers.at(index)(std::unexpected(scoof::https::HttpsFailure{.error = std::make_error_code(std::errc::connection_reset)}));
        }

        // The index of the latest request whose target starts with `prefix`, if any.
        std::optional<std::size_t> latest(const std::string_view prefix) const {
            for (std::size_t i = requests.size(); i-- > 0;) {
                if (requests[i].target.starts_with(prefix)) {
                    return i;
                }
            }
            return std::nullopt;
        }

        // How many requests' targets start with `prefix`.
        std::size_t count(const std::string_view prefix) const {
            return static_cast<std::size_t>(std::ranges::count_if(requests, [&](const HttpsRequest& request) { return request.target.starts_with(prefix); }));
        }

        // Forgets every request, answered or not, for the next to be counted from 0.
        void clear() {
            requests.clear();
            handlers.clear();
        }
    };

    // An answer of GET /v5/order/realtime, /history or /v5/position/list of `category`, with
    // `items` in its list.
    std::string page(const std::string_view category, const std::string_view items = "", const std::string_view cursor = "") {
        return std::format(R"({{"retCode":0,"retMsg":"OK","result":{{"list":[{}],"nextPageCursor":"{}","category":"{}"}},"retExtInfo":{{}},"time":1}})", items,
                           cursor, category);
    }

    // An answer of GET /v5/account/wallet-balance: a unified account with `coins` in it.
    std::string wallet(const std::string_view coins = "") {
        return std::format(R"({{"retCode":0,"retMsg":"OK","result":{{"list":[{{"accountType":"UNIFIED","coin":[{}]}}]}},"retExtInfo":{{}},"time":1}})", coins);
    }

    // An order of BTCUSDT as the REST API has it, without a category: a limit buy of 0.010 at
    // 65000.00.
    std::string rest_order(const std::string_view order_id, const std::string_view order_link_id, const std::string_view status,
                           const std::string_view cum_exec_qty = "0") {
        return std::format(R"({{"orderId":"{}","orderLinkId":"{}","symbol":"BTCUSDT","price":"65000.00","qty":"0.010","side":"Buy","positionIdx":0,)"
                           R"("orderStatus":"{}","cancelType":"UNKNOWN","rejectReason":"EC_NoError","avgPrice":"","leavesQty":"","cumExecQty":"{}",)"
                           R"("cumExecValue":"","cumExecFee":"","timeInForce":"GTC","orderType":"Limit","stopOrderType":"","triggerPrice":"0.00",)"
                           R"("reduceOnly":false,"createdTime":"500","updatedTime":"1500"}})",
                           order_id, order_link_id, status, cum_exec_qty);
    }

    // A position of BTCUSDT as the REST API has it: short 0.004 at 65000.00.
    constexpr std::string_view REST_POSITION = R"({"positionIdx":0,"symbol":"BTCUSDT","side":"Sell","size":"0.004","avgPrice":"65000.00",)"
                                               R"("entryPrice":"65000.00","leverage":"10","markPrice":"64900.00","liqPrice":"","bustPrice":"",)"
                                               R"("unrealisedPnl":"0.4","createdTime":"1","updatedTime":"1200","positionStatus":"Normal","seq":1})";

    // An execution of BTCUSDT as the REST API has it: 0.010 bought at 65000.00.
    std::string rest_execution(const std::string_view order_id, const std::string_view order_link_id) {
        return std::format(R"({{"symbol":"BTCUSDT","orderType":"Limit","orderLinkId":"{}","side":"Buy","orderId":"{}","leavesQty":"0",)"
                           R"("execTime":"1400","isMaker":true,"execFee":"0.3","execId":"exec-9","execPrice":"65000.00","orderQty":"0.010",)"
                           R"("orderPrice":"65000.00","execValue":"650","execType":"Trade","execQty":"0.010","seq":2}})",
                           order_link_id, order_id);
    }
}

TEST(BybitSignedRestTest, RequestsCarryBybitHeadersAndNoSecret) {
    const scoof::adapter::ApiCredentials credentials{.key = "the-key", .secret = "the-secret"};
    const std::string body = R"({"category":"linear"})";
    const auto request = scoof::adapter::bybit::signed_request(credentials, NOW, 5000ms, HttpMethod::post, "/v5/order/create", body);

    EXPECT_EQ(request.method, HttpMethod::post);
    EXPECT_EQ(request.target, "/v5/order/create");
    EXPECT_EQ(request.body, body);
    EXPECT_EQ(header(request, "X-BAPI-API-KEY"), "the-key");
    EXPECT_EQ(header(request, "X-BAPI-TIMESTAMP"), "1658384314791");
    EXPECT_EQ(header(request, "X-BAPI-RECV-WINDOW"), "5000");
    EXPECT_EQ(header(request, "X-BAPI-SIGN"), api::rest_signature("the-key", "the-secret", NOW, 5000ms, body));
    EXPECT_EQ(header(request, "Content-Type"), "application/json");
    for (const auto& [name, value]: request.headers) {
        EXPECT_EQ(value.find("the-secret"), std::string::npos) << name;
    }

    // A GET signs its query string, without the '?'.
    const auto get = scoof::adapter::bybit::signed_request(credentials, NOW, 5000ms, HttpMethod::get, "/v5/position/list?category=linear&symbol=BTCUSDT");
    EXPECT_EQ(header(get, "X-BAPI-SIGN"), api::rest_signature("the-key", "the-secret", NOW, 5000ms, "category=linear&symbol=BTCUSDT"));
}

class BybitExecutionClientTest: public testing::Test {
protected:
    static void SetUpTestSuite() {
        certificate = scoof::test::make_localhost_certificate();
    }

    // What a test's fixture changes of the client's config.
    virtual void configure(scoof::live::bybit::ExecutionClientConfig& /*config*/) {}

    void SetUp() override {
        const auto btc = *scoof::Currency::from(8, "BTC");
        const auto usdt = *scoof::Currency::from(8, "USDT");
        const auto linear = *scoof::InstrumentSpec::from(*scoof::InstrumentId::from(LINEAR), Price<>(1, 2), Quantity<>(1, 3), Quantity<>(1, 3));
        instruments.add(*scoof::CryptoPerpetual::from(linear, btc, usdt, usdt, false));
        const auto spot = *scoof::InstrumentSpec::from(*scoof::InstrumentId::from(SPOT), Price<>(1, 2), Quantity<>(1, 6), Quantity<>(1, 6));
        instruments.add(*scoof::CurrencyPair::from(spot, btc, usdt));
        currencies.add(btc);
        currencies.add(usdt);

        scoof::live::bybit::ExecutionClientConfig config;
        config.feed.credentials = {.key = "the-key", .secret = "the-secret"};
        config.feed.endpoint = scoof::ws::WSEndpoint{.host = "localhost", .port = server.port(), .target = "/v5/private"};
        config.feed.stream.ws.ca_certificates = certificate.cert_pem;
        config.feed.stream.backoff = {.initial = 20ms, .jitter = 0.0};
        config.feed.clock = [] { return NOW; };
        config.look_up_delays = {}; // as each test says
        config.sync_retry = 10ms;
        configure(config);
        auto made = std::make_unique<BybitExecutionClient>(
            context, rest.send(), instruments, currencies, std::move(config),
            scoof::live::bybit::ExecutionClientCallbacks{
                .on_request_failed = [this](const OrderRequestFailure& failure) { failures.push_back(failure); },
                .on_synced = [this](const scoof::live::AccountSync& sync) { syncs.push_back(sync); },
                .on_sync_failed = [this](const std::string_view reason) { sync_failures.emplace_back(reason); },
            });
        client = made.get();
        ASSERT_TRUE(engine.register_client(std::move(made)));
        ASSERT_TRUE(engine.start());
        listening = engine.listen_all({.on_event = [this](const Order&, const OrderEvent& event) { events.push_back(event); }});
    }

    Order make(const std::string_view instrument, OrderParams params) {
        return Order::from(spec_of(*instruments.find(instrument)), params, 0ms).value();
    }

    // A good-till-canceled limit buy of 0.010 BTC at 65000.00.
    Order linear_buy(const std::string_view id) {
        return make(LINEAR, {.client_order_id = *ClientOrderId::from(id), .type = OrderType::Limit, .quantity = Quantity<>(10, 3), .price = Price<>(6500000, 2)});
    }

    const Order& order(const std::string_view id) const {
        return *engine.order(*ClientOrderId::from(id));
    }

    template<typename T>
    std::size_t count() const {
        return static_cast<std::size_t>(std::ranges::count_if(events, [](const OrderEvent& event) { return std::holds_alternative<T>(event); }));
    }

    // Logs the private stream's connection `connection` in, and lets it subscribe.
    void authenticate(const std::size_t connection = 0) {
        ASSERT_TRUE(run_until(context, [&] { return server.received_on(connection).size() == 1; }));
        server.send(std::string(AUTH_OK));
        ASSERT_TRUE(run_until(context, [&] { return server.received_on(connection).size() == 2; }));
    }

    // Answers the sync's requests: the linear positions and open orders, settled in USDT, the
    // spot open orders, and the coins of the wallet, as given.
    void answer_sync(const std::string_view linear_positions = "", const std::string_view linear_orders = "", const std::string_view spot_orders = "",
                     const std::string_view coins = "") {
        ASSERT_TRUE(run_until(context, [&] { return rest.count("/v5/position/list") + rest.count("/v5/order/realtime") + rest.count("/v5/account/wallet-balance") >= 4; }));
        rest.answer(*rest.latest("/v5/position/list?category=linear&settleCoin=USDT"), page("linear", linear_positions));
        rest.answer(*rest.latest("/v5/order/realtime?category=linear&settleCoin=USDT"), page("linear", linear_orders));
        rest.answer(*rest.latest("/v5/order/realtime?category=spot"), page("spot", spot_orders));
        rest.answer(*rest.latest("/v5/account/wallet-balance"), wallet(coins));
    }

    // Logs in, and syncs an account with nothing in it; the requests are forgotten after.
    void log_in() {
        authenticate();
        answer_sync();
        ASSERT_TRUE(client->ready());
        rest.clear();
    }

    static inline scoof::test::Certificate certificate;
    scoof::test::WsTestServer server{certificate};
    scoof::io::IOContext context;
    scoof::Instruments instruments;
    scoof::Currencies currencies;
    FakeRest rest;
    std::vector<OrderRequestFailure> failures;
    std::vector<scoof::live::AccountSync> syncs;
    std::vector<std::string> sync_failures;
    std::vector<OrderEvent> events;
    scoof::ManualClock clock{NOW};
    scoof::ExecutionEngine engine{instruments, clock};
    scoof::ExecutionEngine::Listening listening;
    BybitExecutionClient* client = nullptr; // the engine's
};

TEST_F(BybitExecutionClientTest, SubmitPostsASignedOrderAndTheAnswerAcceptsIt) {
    ASSERT_TRUE(engine.submit(linear_buy("abc-1"), OWNER));

    ASSERT_EQ(rest.requests.size(), 1u);
    const HttpsRequest& request = rest.requests[0];
    EXPECT_EQ(request.method, HttpMethod::post);
    EXPECT_EQ(request.target, api::CREATE_ORDER_PATH);
    EXPECT_EQ(request.body, R"({"category":"linear","symbol":"BTCUSDT","side":"Buy","orderType":"Limit","qty":"0.010","price":"65000.00",)"
                            R"("timeInForce":"GTC","orderLinkId":"abc-1"})");
    EXPECT_EQ(header(request, "X-BAPI-SIGN"), api::rest_signature("the-key", "the-secret", NOW, api::DEFAULT_RECV_WINDOW, request.body));
    EXPECT_EQ(order("abc-1").status(), OrderStatus::Submitted);

    rest.answer(0, placed("abc-1", "1321003749386327552"));
    EXPECT_EQ(order("abc-1").status(), OrderStatus::Accepted);
    EXPECT_EQ(order("abc-1").venue_order_id()->value(), "1321003749386327552");
    EXPECT_EQ(count<scoof::OrderAccepted>(), 1u);
    EXPECT_EQ(client->stats().submits, 1u);
}

TEST_F(BybitExecutionClientTest, AnOrderBybitRefusesIsRejectedWithItsReason) {
    ASSERT_TRUE(engine.submit(linear_buy("abc1"), OWNER));
    rest.answer(0, refused(110007, "ab not enough for new order"));
    EXPECT_EQ(order("abc1").status(), OrderStatus::Rejected);
    EXPECT_EQ(order("abc1").reject_reason(), "110007 ab not enough for new order");
    EXPECT_TRUE(failures.empty());
    EXPECT_EQ(client->stats().refused, 1u);
}

TEST_F(BybitExecutionClientTest, AnAnswerGivesAVenueTimeOnlyWhenTheVenueDid) {
    const auto first = [this]<typename T>(std::type_identity<T>) -> const T* {
        for (const OrderEvent& event: events) {
            if (const auto* found = std::get_if<T>(&event)) {
                return found;
            }
        }
        return nullptr;
    };

    ASSERT_TRUE(engine.submit(linear_buy("abc1"), OWNER));
    rest.answer(0, placed("abc1", "1"));
    const auto* accepted = first(std::type_identity<scoof::OrderAccepted>{});
    ASSERT_NE(accepted, nullptr);
    EXPECT_EQ(accepted->ts_venue, 1672211918471ms);

    ASSERT_TRUE(engine.submit(linear_buy("abc2"), OWNER));
    rest.answer(1, refused(110007, "ab not enough for new order"));
    const auto* rejected = first(std::type_identity<scoof::OrderRejected>{});
    ASSERT_NE(rejected, nullptr);
    EXPECT_FALSE(rejected->ts_venue);
}

TEST_F(BybitExecutionClientTest, AnOrderWhoseAnswerIsLostStaysSubmitted) {
    ASSERT_TRUE(engine.submit(linear_buy("abc1"), OWNER));
    rest.lose(0);
    EXPECT_EQ(order("abc1").status(), OrderStatus::Submitted);
    ASSERT_EQ(failures.size(), 1u);
    EXPECT_EQ(failures[0].request, OrderRequest::submit);
    EXPECT_TRUE(failures[0].outcome_unknown);

    // Bybit's server timeout says as much, as does an answer that is no JSON.
    ASSERT_TRUE(engine.submit(linear_buy("abc2"), OWNER));
    rest.answer(1, refused(10000, "Server Timeout"));
    ASSERT_TRUE(engine.submit(linear_buy("abc3"), OWNER));
    rest.answer(2, "<html>Bad Gateway</html>", 502);
    EXPECT_EQ(order("abc2").status(), OrderStatus::Submitted);
    EXPECT_EQ(order("abc3").status(), OrderStatus::Submitted);
    EXPECT_EQ(failures.size(), 3u);
    EXPECT_EQ(rest.requests.size(), 3u);
    EXPECT_EQ(client->stats().unknown, 3u);
}

TEST_F(BybitExecutionClientTest, StopsAreConditionalOrdersTriggeredTheWayTheyFace) {
    // A buy stop triggers as the market rises to it, a sell stop as it falls.
    ASSERT_TRUE(engine.submit(make(LINEAR, {.client_order_id = *ClientOrderId::from("stop1"), .side = OrderSide::Buy, .type = OrderType::StopMarket,
                                            .quantity = Quantity<>(10, 3), .trigger_price = Price<>(7000000, 2), .time_in_force = TimeInForce::ImmediateOrCancel}),
                              OWNER));
    ASSERT_TRUE(engine.submit(make(LINEAR, {.client_order_id = *ClientOrderId::from("stop2"), .side = OrderSide::Sell, .type = OrderType::StopLimit,
                                            .quantity = Quantity<>(10, 3), .price = Price<>(5900000, 2), .trigger_price = Price<>(6000000, 2),
                                            .reduce_only = true}),
                              OWNER));
    ASSERT_EQ(rest.requests.size(), 2u);
    EXPECT_EQ(rest.requests[0].body, R"({"category":"linear","symbol":"BTCUSDT","side":"Buy","orderType":"Market","qty":"0.010",)"
                                     R"("triggerDirection":1,"triggerPrice":"70000.00","orderLinkId":"stop1"})");
    EXPECT_EQ(rest.requests[1].body, R"({"category":"linear","symbol":"BTCUSDT","side":"Sell","orderType":"Limit","qty":"0.010","price":"59000.00",)"
                                     R"("triggerDirection":2,"triggerPrice":"60000.00","timeInForce":"GTC","orderLinkId":"stop2","reduceOnly":true})");
}

TEST_F(BybitExecutionClientTest, SpotMarketOrdersAreSizedInTheBaseCoin) {
    ASSERT_TRUE(engine.submit(make(SPOT, {.client_order_id = *ClientOrderId::from("mkt1"), .type = OrderType::Market, .quantity = Quantity<>(1500, 6),
                                          .time_in_force = TimeInForce::ImmediateOrCancel}),
                              OWNER));
    ASSERT_EQ(rest.requests.size(), 1u);
    EXPECT_EQ(rest.requests[0].body, R"({"category":"spot","symbol":"BTCUSDT","side":"Buy","orderType":"Market","qty":"0.001500","orderLinkId":"mkt1",)"
                                     R"("marketUnit":"baseCoin"})");
}

TEST_F(BybitExecutionClientTest, ASpotOrderIsNoReduceOnlyOne) {
    ASSERT_TRUE(engine.submit(make(SPOT, {.client_order_id = *ClientOrderId::from("sell1"), .side = OrderSide::Sell, .type = OrderType::Market,
                                          .quantity = Quantity<>(1500, 6), .time_in_force = TimeInForce::ImmediateOrCancel, .reduce_only = true}),
                              OWNER));
    ASSERT_EQ(rest.requests.size(), 1u);
    EXPECT_EQ(rest.requests[0].body, R"({"category":"spot","symbol":"BTCUSDT","side":"Sell","orderType":"Market","qty":"0.001500","orderLinkId":"sell1",)"
                                     R"("marketUnit":"baseCoin"})");
}

TEST_F(BybitExecutionClientTest, OrdersBybitCannotTakeAreRejectedWithoutBeingSent) {
    // A stop on spot, and an id Bybit does not take.
    ASSERT_TRUE(engine.submit(make(SPOT, {.client_order_id = *ClientOrderId::from("stop1"), .side = OrderSide::Sell, .type = OrderType::StopMarket,
                                          .quantity = Quantity<>(1500, 6), .trigger_price = Price<>(6000000, 2)}),
                              OWNER));
    EXPECT_EQ(order("stop1").status(), OrderStatus::Rejected);
    ASSERT_TRUE(engine.submit(linear_buy("has.dot"), OWNER));
    EXPECT_EQ(order("has.dot").status(), OrderStatus::Rejected);
    EXPECT_TRUE(rest.requests.empty());
    EXPECT_EQ(client->stats().invalid, 2u);
}

TEST_F(BybitExecutionClientTest, ModifyAndCancelAreSentAndTheirRefusalsTold) {
    ASSERT_TRUE(engine.submit(linear_buy("abc1"), OWNER));
    rest.answer(0, placed("abc1", "1"));

    ASSERT_TRUE(engine.modify({.client_order_id = *ClientOrderId::from("abc1"), .quantity = Quantity<>(20, 3), .price = Price<>(6490000, 2)}));
    ASSERT_EQ(rest.requests.size(), 2u);
    EXPECT_EQ(rest.requests[1].target, api::AMEND_ORDER_PATH);
    EXPECT_EQ(rest.requests[1].body, R"({"category":"linear","symbol":"BTCUSDT","orderLinkId":"abc1","qty":"0.020","price":"64900.00"})");
    rest.answer(1, refused(110001, "order not exists or too late to replace"));
    ASSERT_EQ(failures.size(), 1u);
    EXPECT_EQ(failures[0].request, OrderRequest::modify);
    EXPECT_EQ(failures[0].reason, "modify: 110001 order not exists or too late to replace");
    EXPECT_FALSE(failures[0].outcome_unknown);
    EXPECT_EQ(order("abc1").status(), OrderStatus::Accepted);

    // A trigger price for an order without one is not sent.
    ASSERT_TRUE(engine.modify({.client_order_id = *ClientOrderId::from("abc1"), .trigger_price = Price<>(6000000, 2)}));
    EXPECT_EQ(rest.requests.size(), 2u);
    EXPECT_EQ(failures.size(), 2u);

    ASSERT_TRUE(engine.cancel(*ClientOrderId::from("abc1")));
    ASSERT_EQ(rest.requests.size(), 3u);
    EXPECT_EQ(rest.requests[2].target, api::CANCEL_ORDER_PATH);
    EXPECT_EQ(rest.requests[2].body, R"({"category":"linear","symbol":"BTCUSDT","orderLinkId":"abc1"})");
    rest.answer(2, placed("abc1", "1"));
    EXPECT_EQ(failures.size(), 2u);
    EXPECT_EQ(order("abc1").status(), OrderStatus::Accepted); // the cancel itself comes with the push
}

TEST_F(BybitExecutionClientTest, PushesFillTheOrderAndAreTakenOnceWithTheAnswer) {
    log_in();
    ASSERT_TRUE(engine.submit(linear_buy("abc1"), OWNER));
    // The push comes before the answer, which then says nothing new.
    server.send(order_push("abc1", "New"));
    ASSERT_TRUE(run_until(context, [&] { return order("abc1").status() == OrderStatus::Accepted; }));
    rest.answer(0, placed("abc1", "venue-1"));
    EXPECT_EQ(count<scoof::OrderAccepted>(), 1u);

    // Fills come on their own topic.
    server.send(execution_push("abc1", "0.004"));
    ASSERT_TRUE(run_until(context, [&] { return order("abc1").status() == OrderStatus::PartiallyFilled; }));
    EXPECT_EQ(order("abc1").filled_quantity(), Quantity<>(4, 3));
    EXPECT_EQ(engine.position(*scoof::InstrumentId::from(LINEAR))->quantity(), Quantity<>(4, 3));

    // Canceled with its fill counted: closed at once.
    server.send(order_push("abc1", "PartiallyFilledCanceled", "0.004"));
    ASSERT_TRUE(run_until(context, [&] { return order("abc1").status() == OrderStatus::Canceled; }));
}

TEST_F(BybitExecutionClientTest, FundingReachesTheEnginesPosition) {
    // Short 0.004, from the sync, then paid funding at a rate above zero.
    authenticate();
    answer_sync(REST_POSITION);
    ASSERT_TRUE(client->ready());
    server.send(R"({"topic":"execution","creationTime":1,"data":[{"category":"linear","symbol":"BTCUSDT","execFee":"-0.13020",)"
                R"("execId":"funding-1","execPrice":"65100.00","execQty":"0.004","execType":"Funding","feeRate":"0.0005","isMaker":false,)"
                R"("orderId":"","orderLinkId":"","side":"Sell","execTime":"28800000","seq":2}]})");
    const auto id = *scoof::InstrumentId::from(LINEAR);
    ASSERT_TRUE(run_until(context, [&] { return engine.position(id)->funding().raw() != 0; }));
    EXPECT_EQ(engine.position(id)->funding(), scoof::Money<>(13020, 5)); // received
    EXPECT_EQ(engine.position(id)->quantity(), Quantity<>(4, 3));
    EXPECT_EQ(engine.stats().funding_payments, 1u);
    EXPECT_EQ(client->stats().unhandled, 0u);
}

TEST_F(BybitExecutionClientTest, AClientIdInUseIsRejectedLeavingTheOtherOrder) {
    log_in();
    // Placed elsewhere under the same id, and tracked from its push.
    server.send(order_push("abc1", "New"));
    const auto id = *ClientOrderId::from("abc1");
    ASSERT_TRUE(run_until(context, [&] { return client->feed().tracker().order(id) != nullptr; }));

    ASSERT_TRUE(engine.submit(linear_buy("abc1"), OWNER));
    EXPECT_EQ(order("abc1").status(), OrderStatus::Rejected);
    EXPECT_TRUE(rest.requests.empty());
    EXPECT_EQ(client->feed().tracker().order(id)->status(), OrderStatus::Accepted);
}

TEST_F(BybitExecutionClientTest, AnAnswerAfterTheClientIsGoneIsDropped) {
    ASSERT_TRUE(engine.submit(linear_buy("abc1"), OWNER));
    auto handler = std::move(rest.handlers[0]);
    listening = {};
    std::destroy_at(&engine); // and the client with it
    handler(scoof::https::HttpsResponse{.status = 200, .body = placed("abc1", "1")});
    std::construct_at(&engine, instruments, clock); // for the fixture to destroy
}

TEST_F(BybitExecutionClientTest, ALoginSyncsThePositionsAndOpenOrdersBeforeItIsReady) {
    authenticate();
    ASSERT_TRUE(run_until(context, [&] { return rest.requests.size() == 4; }));
    EXPECT_FALSE(client->ready());

    // Signed GETs, of the categories and settle coins of the instruments loaded.
    const HttpsRequest& positions = rest.requests[*rest.latest("/v5/position/list")];
    EXPECT_EQ(positions.method, HttpMethod::get);
    EXPECT_EQ(positions.target, "/v5/position/list?category=linear&settleCoin=USDT&limit=200");
    EXPECT_EQ(header(positions, "X-BAPI-SIGN"), api::rest_signature("the-key", "the-secret", NOW, api::DEFAULT_RECV_WINDOW, "category=linear&settleCoin=USDT&limit=200"));
    EXPECT_TRUE(rest.latest("/v5/order/realtime?category=linear&settleCoin=USDT&limit=50"));
    EXPECT_TRUE(rest.latest("/v5/order/realtime?category=spot&limit=50"));
    EXPECT_TRUE(rest.latest("/v5/account/wallet-balance?accountType=UNIFIED"));

    // A position, an order left from before, and a wallet of no BTC, so the pair holds none.
    answer_sync(REST_POSITION, rest_order("venue-7", "left-1", "New"), "",
                R"({"coin":"BTC","walletBalance":"0","locked":"0"},{"coin":"USDT","walletBalance":"1000.5","locked":"0"})");
    EXPECT_TRUE(client->ready());
    const scoof::Position* position = engine.position(*scoof::InstrumentId::from(LINEAR));
    ASSERT_NE(position, nullptr);
    EXPECT_EQ(position->side(), scoof::PositionSide::Short);
    EXPECT_EQ(position->quantity(), Quantity<>(4, 3));
    ASSERT_EQ(syncs.size(), 1u);
    EXPECT_EQ(syncs[0].positions, 1u);
    EXPECT_EQ(syncs[0].balances, 2u);
    EXPECT_EQ(syncs[0].open_orders, 1u);
    EXPECT_EQ(syncs[0].foreign_orders, 1u);
    EXPECT_EQ(syncs[0].foreign_canceled, 0u);
    EXPECT_EQ(client->feed().tracker().order(*ClientOrderId::from("left-1"))->status(), OrderStatus::Accepted);
    EXPECT_EQ(rest.count("/v5/order/cancel"), 0u); // not unless asked
    ASSERT_NE(engine.balance("BYBIT", "USDT"), nullptr);
    EXPECT_EQ(engine.balance("BYBIT", "USDT")->total(), scoof::Money<>(100050000000, 8));
    const scoof::Position* spot = engine.position(*scoof::InstrumentId::from(SPOT));
    ASSERT_NE(spot, nullptr);
    EXPECT_FALSE(spot->is_open());
}

TEST_F(BybitExecutionClientTest, TheWalletSeedsThePairsPositionLessTheReserve) {
    engine.set_reference_prices([](const scoof::InstrumentId&) { return Price<>(6500000, 2); });
    ASSERT_TRUE(engine.set_reserve("BYBIT", "BTC", scoof::Money<>(1, 1)));
    authenticate();
    answer_sync("", "", "", R"({"coin":"BTC","walletBalance":"0.35","locked":"0.05"})");
    ASSERT_TRUE(client->ready());
    const scoof::Position* spot = engine.position(*scoof::InstrumentId::from(SPOT));
    ASSERT_NE(spot, nullptr);
    EXPECT_EQ(spot->quantity(), Quantity<>(250000, 6));
    EXPECT_EQ(spot->average_open_price(), Price<>(6500000, 2));
    EXPECT_EQ(client->stats().unhandled, 0u);

    // A push of the wallet as it changes is checked against it.
    server.send(R"({"id":"x","topic":"wallet","creationTime":1,"data":[{"accountType":"UNIFIED","coin":[{"coin":"BTC","walletBalance":"0.5"}]}]})");
    ASSERT_TRUE(run_until(context, [&] { return engine.stats().position_mismatches == 1; }));
}

TEST_F(BybitExecutionClientTest, ASyncFollowsThePages) {
    authenticate();
    ASSERT_TRUE(run_until(context, [&] { return rest.requests.size() == 4; }));
    rest.answer(*rest.latest("/v5/position/list"), page("linear"));
    rest.answer(*rest.latest("/v5/order/realtime?category=spot"), page("spot"));
    rest.answer(*rest.latest("/v5/account/wallet-balance"), wallet());
    rest.answer(*rest.latest("/v5/order/realtime?category=linear"), page("linear", rest_order("venue-7", "left-1", "New"), "page%3D2"));
    EXPECT_FALSE(client->ready());

    const auto next = rest.latest("/v5/order/realtime?category=linear&settleCoin=USDT&limit=50&cursor=page%3D2");
    ASSERT_TRUE(next);
    rest.answer(*next, page("linear", rest_order("venue-8", "left-2", "PartiallyFilled", "0.004")));
    EXPECT_TRUE(client->ready());
    ASSERT_EQ(syncs.size(), 1u);
    EXPECT_EQ(syncs[0].open_orders, 2u);
}

TEST_F(BybitExecutionClientTest, AFailedSyncIsTriedAgain) {
    authenticate();
    ASSERT_TRUE(run_until(context, [&] { return rest.requests.size() == 4; }));
    rest.answer(*rest.latest("/v5/position/list"), refused(10003, "API key is invalid."));
    rest.answer(*rest.latest("/v5/order/realtime?category=linear"), page("linear"));
    rest.answer(*rest.latest("/v5/order/realtime?category=spot"), page("spot"));
    rest.answer(*rest.latest("/v5/account/wallet-balance"), wallet());
    ASSERT_EQ(sync_failures.size(), 1u);
    EXPECT_EQ(sync_failures[0], "10003 API key is invalid.");
    EXPECT_FALSE(client->ready());

    ASSERT_TRUE(run_until(context, [&] { return rest.count("/v5/position/list") == 2; }));
    answer_sync();
    EXPECT_TRUE(client->ready());
    EXPECT_EQ(syncs.size(), 1u);
}

TEST_F(BybitExecutionClientTest, OrdersClosedWhileTheStreamWasDownAreLookedUpWithTheirFills) {
    log_in();
    ASSERT_TRUE(engine.submit(linear_buy("abc1"), OWNER));
    rest.answer(0, placed("abc1", "venue-1"));
    ASSERT_EQ(order("abc1").status(), OrderStatus::Accepted);
    rest.clear();

    // Filled while the stream was down: the sync on logging in again does not find it open.
    server.drop();
    authenticate(1);
    answer_sync();
    ASSERT_TRUE(run_until(context, [&] { return rest.latest("/v5/order/realtime?category=linear&orderId=venue-1").has_value(); }));
    rest.answer(*rest.latest("/v5/order/realtime?category=linear&orderId=venue-1"), page("linear", rest_order("venue-1", "abc1", "Filled", "0.010")));

    // Its fills first, which the stream missed.
    const auto fills = rest.latest("/v5/execution/list?category=linear&orderId=venue-1&limit=100");
    ASSERT_TRUE(fills);
    rest.answer(*fills, page("linear", rest_execution("venue-1", "abc1")));
    EXPECT_EQ(order("abc1").status(), OrderStatus::Filled);
    EXPECT_EQ(engine.position(*scoof::InstrumentId::from(LINEAR))->quantity(), Quantity<>(10, 3));
    ASSERT_EQ(syncs.size(), 2u);
    EXPECT_EQ(syncs[1].looked_up, 1u);
}

namespace {
    // Foreign orders canceled by the sync.
    class BybitCancelingClientTest: public BybitExecutionClientTest {
    protected:
        void configure(scoof::live::bybit::ExecutionClientConfig& config) override {
            config.cancel_foreign_orders = true;
        }
    };

    // Lost submits looked up at once, twice.
    class BybitLookingUpClientTest: public BybitExecutionClientTest {
    protected:
        void configure(scoof::live::bybit::ExecutionClientConfig& config) override {
            config.look_up_delays = {1ms, 1ms};
        }
    };
}

TEST_F(BybitCancelingClientTest, OrdersLeftFromBeforeAreCanceledByBybitsId) {
    authenticate();
    answer_sync("", rest_order("venue-7", "left-1", "New"), "");
    ASSERT_EQ(rest.count("/v5/order/cancel"), 1u);
    EXPECT_EQ(rest.requests[*rest.latest("/v5/order/cancel")].body, R"({"category":"linear","symbol":"BTCUSDT","orderId":"venue-7"})");
    ASSERT_EQ(syncs.size(), 1u);
    EXPECT_EQ(syncs[0].foreign_canceled, 1u);
}

TEST_F(BybitLookingUpClientTest, ALostSubmitBybitHasIsAccepted) {
    log_in();
    ASSERT_TRUE(engine.submit(linear_buy("abc1"), OWNER));
    rest.lose(0);
    ASSERT_TRUE(run_until(context, [&] { return rest.latest("/v5/order/realtime").has_value(); }));
    const HttpsRequest& asked = rest.requests[*rest.latest("/v5/order/realtime")];
    EXPECT_EQ(asked.target, "/v5/order/realtime?category=linear&orderLinkId=abc1");
    rest.answer(*rest.latest("/v5/order/realtime"), page("linear", rest_order("venue-1", "abc1", "New")));
    EXPECT_EQ(order("abc1").status(), OrderStatus::Accepted);
    EXPECT_EQ(order("abc1").venue_order_id()->value(), "venue-1");
    EXPECT_EQ(client->stats().look_ups, 1u);
}

TEST_F(BybitLookingUpClientTest, ALostSubmitBybitNeverHadIsRejectedAfterTheLastLookUp) {
    log_in();
    ASSERT_TRUE(engine.submit(linear_buy("abc1"), OWNER));
    rest.lose(0);
    for (std::size_t attempt = 1; attempt <= 2; ++attempt) {
        // Neither open nor in the history.
        ASSERT_TRUE(run_until(context, [&] { return rest.count("/v5/order/realtime") == attempt; }));
        rest.answer(*rest.latest("/v5/order/realtime"), page("linear"));
        ASSERT_TRUE(run_until(context, [&] { return rest.count("/v5/order/history") == attempt; }));
        EXPECT_EQ(rest.requests[*rest.latest("/v5/order/history")].target, "/v5/order/history?category=linear&orderLinkId=abc1");
        if (attempt == 1) {
            rest.answer(*rest.latest("/v5/order/history"), page("linear"));
            EXPECT_EQ(order("abc1").status(), OrderStatus::Submitted); // asked again
        }
    }
    rest.answer(*rest.latest("/v5/order/history"), page("linear"));
    EXPECT_EQ(order("abc1").status(), OrderStatus::Rejected);
    EXPECT_NE(order("abc1").reject_reason().find("no such order"), std::string_view::npos);
}

TEST_F(BybitLookingUpClientTest, APushNeedsNoLookUp) {
    log_in();
    ASSERT_TRUE(engine.submit(linear_buy("abc1"), OWNER));
    server.send(order_push("abc1", "New"));
    ASSERT_TRUE(run_until(context, [&] { return order("abc1").status() == OrderStatus::Accepted; }));
    rest.lose(0);
    run_for(context, 20ms);
    EXPECT_EQ(rest.count("/v5/order/realtime"), 0u);
    EXPECT_EQ(client->stats().look_ups, 0u);
}

TEST(BybitExecutionNames, NameEachError) {
    EXPECT_EQ(to_string(scoof::live::bybit::QueryErrc::unreadable), "unreadable");
    EXPECT_EQ(to_string(scoof::live::bybit::QueryErrc::rejected), "rejected");
    EXPECT_EQ(to_string(scoof::live::OrderConversionErrc::invalid_client_order_id), "invalid client order id");
    EXPECT_EQ(to_string(scoof::live::OrderConversionErrc::nothing_to_amend), "nothing to amend");
}
