// Tests for OKX's signed REST requests and OkxExecutionClient, under a real ExecutionEngine: the
// test answers the client's REST requests itself, and plays OKX's private stream from a local
// WebSocket server.

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <expected>
#include <format>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "WsTestServer.h"
#include "adapter/okx/instrument/InstrumentLoader.h"
#include "adapter/okx/rest/SignedRest.h"
#include "engine/execution/ExecutionEngine.h"
#include "engine/time/ManualClock.h"
#include "live/okx/OkxExecutionClient.h"
#include "protocol/okx/Endpoints.h"
#include "protocol/okx/trade/TradeRequests.h"
#include "support/adapter_test_utils.h"
#include "support/okx_test_data.h"

namespace {
    namespace api = scoof::okx;
    namespace data = scoof::adapter::okx::test;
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
    using scoof::adapter::test::run_until;
    using scoof::https::HttpMethod;
    using scoof::https::HttpsRequest;
    using scoof::live::OrderRequest;
    using scoof::live::OrderRequestFailure;
    using scoof::live::okx::OkxExecutionClient;
    using scoof::protocol::Decimal;
    using namespace std::chrono_literals;

    constexpr auto NOW = 1'607'418'537'715ms; // 2020-12-08T09:08:57.715Z
    constexpr std::string_view SWAP = "BTC-USDT-SWAP.OKX";
    constexpr std::string_view SPOT = "BTC-USDT.OKX";
    constexpr std::string_view OWNER = "strategy";

    constexpr std::string_view LOGIN_OK = R"({"event":"login","code":"0","msg":"","connId":"c1"})";

    std::string placed(const std::string_view cl_ord_id, const std::string_view ord_id) {
        return std::format(R"({{"code":"0","msg":"","data":[{{"clOrdId":"{}","ordId":"{}","sCode":"0","sMsg":"Order placed","tag":"","ts":"1695190491421"}}]}})",
                           cl_ord_id, ord_id);
    }

    std::string failed(const std::string_view cl_ord_id, const std::string_view code, const std::string_view message) {
        return std::format(R"({{"code":"1","msg":"All operations failed","data":[{{"clOrdId":"{}","ordId":"","sCode":"{}","sMsg":"{}","tag":"","ts":"1"}}]}})",
                           cl_ord_id, code, message);
    }

    // A push of channel "orders" of the swap order `cl_ord_id`, of 2.5 contracts at 65000.0:
    // live, or with a fill of `fill_size` contracts.
    std::string order_push(const std::string_view cl_ord_id, const std::string_view state, const std::string_view fill_size = "") {
        const bool fill = !fill_size.empty();
        return std::format(R"({{"arg":{{"channel":"orders","instType":"ANY"}},"data":[{{"instType":"SWAP","instId":"BTC-USDT-SWAP",)"
                           R"("ordId":"venue-1","clOrdId":"{}","px":"65000.0","sz":"2.5","ordType":"limit","side":"buy","posSide":"net","tdMode":"cross",)"
                           R"("fillPx":"{}","tradeId":"{}","fillSz":"{}","fillTime":"2000","fillFee":"{}","fillFeeCcy":"USDT","execType":"{}",)"
                           R"("accFillSz":"{}","avgPx":"","state":"{}","lever":"","feeCcy":"","fee":"","pnl":"0","uTime":"2000","cTime":"500",)"
                           R"("reduceOnly":"false"}}]}})",
                           cl_ord_id, fill ? "65000.0" : "", fill ? "t1" : "", fill_size, fill ? "-0.01" : "", fill ? "M" : "", fill ? fill_size : "0", state);
    }

    // The value of the header `name` of `request`, if it has one.
    std::optional<std::string> header(const HttpsRequest& request, const std::string_view name) {
        for (const auto& [key, value]: request.headers) {
            if (key == name) {
                return value;
            }
        }
        return std::nullopt;
    }

    // Stands in for OKX's REST host: keeps what it is sent, for the test to answer.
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
    };
}

TEST(OkxSignedRestTest, RequestsCarryOkxHeadersAndNoSecret) {
    const scoof::adapter::ApiCredentials credentials{.key = "the-key", .secret = "the-secret", .passphrase = "the-phrase"};
    const std::string body = R"({"instId":"BTC-USDT"})";
    const auto request = scoof::adapter::okx::signed_request(credentials, false, NOW, HttpMethod::post, "/api/v5/trade/order", body);

    EXPECT_EQ(request.method, HttpMethod::post);
    EXPECT_EQ(request.target, "/api/v5/trade/order");
    EXPECT_EQ(request.body, body);
    EXPECT_EQ(header(request, "OK-ACCESS-KEY"), "the-key");
    EXPECT_EQ(header(request, "OK-ACCESS-PASSPHRASE"), "the-phrase");
    EXPECT_EQ(header(request, "OK-ACCESS-TIMESTAMP"), "2020-12-08T09:08:57.715Z");
    EXPECT_EQ(header(request, "OK-ACCESS-SIGN"), api::rest_signature("the-secret", "2020-12-08T09:08:57.715Z", "POST", "/api/v5/trade/order", body));
    EXPECT_EQ(header(request, "Content-Type"), "application/json");
    EXPECT_EQ(header(request, "x-simulated-trading"), std::nullopt);
    for (const auto& [name, value]: request.headers) {
        EXPECT_EQ(value.find("the-secret"), std::string::npos) << name;
    }

    // The demo's, and a GET, which signs its query.
    const auto demo = scoof::adapter::okx::signed_request(credentials, true, NOW, HttpMethod::get, "/api/v5/account/positions?instType=SWAP");
    EXPECT_EQ(header(demo, "x-simulated-trading"), "1");
    EXPECT_EQ(header(demo, "OK-ACCESS-SIGN"), api::rest_signature("the-secret", "2020-12-08T09:08:57.715Z", "GET", "/api/v5/account/positions?instType=SWAP", ""));
}

TEST(OkxContractSizesTest, ContractsAreTheInverseOfQuantity) {
    scoof::adapter::okx::ContractSizes sizes;
    sizes.set("BTC-USDT-SWAP", Decimal(1, 2)); // 0.01 BTC a contract
    sizes.set("ODD-USDT-SWAP", Decimal(3, 2)); // 0.03

    EXPECT_EQ(sizes.contracts("BTC-USDT-SWAP", Quantity<>(25, 3)), Decimal(25, 1)); // 0.025 BTC is 2.5
    EXPECT_EQ(sizes.contracts("BTC-USDT-SWAP", Quantity<>(3, 0)), Decimal(300, 0));
    EXPECT_EQ(sizes.contracts("BTC-USDT-SWAP", Quantity<>(1, 4)), Decimal(1, 2));
    EXPECT_EQ(sizes.contracts("BTC-USDT-SWAP", Quantity<>(0, 3)), Decimal(0, 0));
    EXPECT_EQ(sizes.contracts("ODD-USDT-SWAP", Quantity<>(6, 2)), Decimal(2, 0));
    EXPECT_EQ(sizes.contracts("ODD-USDT-SWAP", Quantity<>(1, 2)), std::nullopt); // a third
    // Sized as the model sizes it: spot, inverse contracts.
    EXPECT_EQ(sizes.contracts("BTC-USDT", Quantity<>(15, 4)), Decimal(15, 4));
}

class OkxExecutionClientTest: public testing::Test {
protected:
    static void SetUpTestSuite() {
        certificate = scoof::test::make_localhost_certificate();
    }

    void SetUp() override {
        scoof::adapter::okx::InstrumentLoader loader(
            [](const std::string& target, FetchHandler handler) {
                const bool swaps = target == api::instruments_target(api::InstType::Swap);
                handler(scoof::https::HttpsResponse{.status = 200, .body = std::string(swaps ? data::SWAP_INSTRUMENTS : data::SPOT_INSTRUMENTS)});
            },
            instruments, currencies, sizes);
        const std::array types{api::InstType::Spot, api::InstType::Swap};
        loader.load(types, [](auto outcome) { EXPECT_TRUE(outcome); });

        scoof::live::okx::ExecutionClientConfig config;
        config.feed.credentials = {.key = "the-key", .secret = "the-secret", .passphrase = "the-phrase"};
        config.feed.endpoint = scoof::ws::WSEndpoint{.host = "localhost", .port = server.port(), .target = "/ws/v5/private"};
        config.feed.stream.ws.ca_certificates = certificate.cert_pem;
        config.feed.stream.backoff = {.initial = 20ms, .jitter = 0.0};
        config.feed.clock = [] { return NOW; };
        config.funding_poll = funding_poll;
        config.spot_trade_mode = spot_trade_mode;
        auto made = std::make_unique<OkxExecutionClient>(context, rest.send(), instruments, currencies, sizes, std::move(config),
                                                         scoof::live::okx::ExecutionClientCallbacks{
                                                             .on_request_failed = [this](const OrderRequestFailure& failure) { failures.push_back(failure); },
                                                         });
        client = made.get();
        ASSERT_TRUE(engine.register_client(std::move(made)));
        ASSERT_TRUE(engine.start());
        listening = engine.listen_all({.on_event = [this](const Order&, const OrderEvent& event) { events.push_back(event); }});
    }

    Order make(const std::string_view id, const std::string_view instrument, const OrderParams& params) {
        auto with_id = params;
        with_id.client_order_id = *ClientOrderId::from(id);
        return Order::from(spec_of(*instruments.find(instrument)), with_id, 0ms).value();
    }

    // A good-till-canceled limit buy of 0.025 BTC, 2.5 contracts, at 65000.0.
    Order swap_buy(const std::string_view id) {
        return make(id, SWAP,
                    {.client_order_id = *ClientOrderId::from(id), .type = OrderType::Limit, .quantity = Quantity<>(25, 3), .price = Price<>(650000, 1)});
    }

    const Order& order(const std::string_view id) const {
        return *engine.order(*ClientOrderId::from(id));
    }

    // How many events of the kind of `T` the engine passed on.
    template<typename T>
    std::size_t count() const {
        return static_cast<std::size_t>(std::ranges::count_if(events, [](const OrderEvent& event) { return std::holds_alternative<T>(event); }));
    }

    static inline scoof::test::Certificate certificate;
    std::chrono::milliseconds funding_poll{0}; // none, unless a test asks for them
    api::TradeMode spot_trade_mode = api::TradeMode::Cash;
    scoof::test::WsTestServer server{certificate};
    scoof::io::IOContext context;
    scoof::Instruments instruments;
    scoof::Currencies currencies;
    scoof::adapter::okx::ContractSizes sizes;
    FakeRest rest;
    std::vector<OrderRequestFailure> failures;
    std::vector<OrderEvent> events;
    scoof::ManualClock clock{NOW};
    scoof::ExecutionEngine engine{instruments, clock};
    scoof::ExecutionEngine::Listening listening;
    OkxExecutionClient* client = nullptr; // the engine's
};

TEST_F(OkxExecutionClientTest, SubmitPostsASignedOrderInContractsAndTheAnswerAcceptsIt) {
    ASSERT_TRUE(engine.submit(swap_buy("abc1"), OWNER));

    ASSERT_EQ(rest.requests.size(), 1u);
    const HttpsRequest& request = rest.requests[0];
    EXPECT_EQ(request.method, HttpMethod::post);
    EXPECT_EQ(request.target, api::PLACE_ORDER_PATH);
    EXPECT_EQ(request.body, R"({"instId":"BTC-USDT-SWAP","tdMode":"cross","clOrdId":"abc1","side":"buy","ordType":"limit","sz":"2.5","px":"65000.0"})");
    EXPECT_EQ(header(request, "OK-ACCESS-SIGN"), api::rest_signature("the-secret", "2020-12-08T09:08:57.715Z", "POST", api::PLACE_ORDER_PATH, request.body));
    EXPECT_EQ(order("abc1").status(), OrderStatus::Submitted);

    rest.answer(0, placed("abc1", "312269865356374016"));
    EXPECT_EQ(order("abc1").status(), OrderStatus::Accepted);
    EXPECT_EQ(order("abc1").venue_order_id()->value(), "312269865356374016");
    EXPECT_EQ(count<scoof::OrderAccepted>(), 1u);
    EXPECT_EQ(client->stats().submits, 1u);
}

TEST_F(OkxExecutionClientTest, AnOrderOkxRefusesIsRejectedWithItsReason) {
    ASSERT_TRUE(engine.submit(swap_buy("abc1"), OWNER));
    rest.answer(0, failed("abc1", "51008", "Order failed. Insufficient USDT balance in account."));

    EXPECT_EQ(order("abc1").status(), OrderStatus::Rejected);
    EXPECT_EQ(order("abc1").reject_reason(), "51008 Order failed. Insufficient USDT balance in account.");
    EXPECT_TRUE(failures.empty());

    // Refused as a whole, as for a bad key.
    ASSERT_TRUE(engine.submit(swap_buy("abc2"), OWNER));
    rest.answer(1, R"({"code":"50111","msg":"Invalid OK-ACCESS-KEY","data":[]})", 401);
    EXPECT_EQ(order("abc2").status(), OrderStatus::Rejected);
    EXPECT_EQ(order("abc2").reject_reason(), "50111 Invalid OK-ACCESS-KEY");
    EXPECT_EQ(client->stats().refused, 2u);
}

TEST_F(OkxExecutionClientTest, AnOrderWhoseAnswerIsLostStaysSubmitted) {
    // OKX may have placed it: it is not rejected, nor sent again.
    ASSERT_TRUE(engine.submit(swap_buy("abc1"), OWNER));
    rest.lose(0);
    EXPECT_EQ(order("abc1").status(), OrderStatus::Submitted);
    ASSERT_EQ(failures.size(), 1u);
    EXPECT_EQ(failures[0].client_order_id.value(), "abc1");
    EXPECT_EQ(failures[0].request, OrderRequest::submit);
    EXPECT_TRUE(failures[0].outcome_unknown);

    // OKX's timeout says as much.
    ASSERT_TRUE(engine.submit(swap_buy("abc2"), OWNER));
    rest.answer(1, R"({"code":"50004","msg":"API endpoint request timeout","data":[]})");
    EXPECT_EQ(order("abc2").status(), OrderStatus::Submitted);
    ASSERT_EQ(failures.size(), 2u);
    EXPECT_TRUE(failures[1].outcome_unknown);
    EXPECT_EQ(rest.requests.size(), 2u);
    EXPECT_EQ(client->stats().unknown, 2u);
}

TEST_F(OkxExecutionClientTest, OrdersOkxCannotTakeAreRejectedWithoutBeingSent) {
    ASSERT_TRUE(engine.submit(make("stop1", SWAP,
                                   {.client_order_id = *ClientOrderId::from("stop1"), .type = OrderType::StopMarket, .quantity = Quantity<>(25, 3),
                                    .trigger_price = Price<>(600000, 1)}),
                              OWNER));
    EXPECT_EQ(order("stop1").status(), OrderStatus::Rejected);
    EXPECT_NE(order("stop1").reject_reason().find("algo"), std::string_view::npos);

    ASSERT_TRUE(engine.submit(swap_buy("not-alnum"), OWNER));
    EXPECT_EQ(order("not-alnum").status(), OrderStatus::Rejected);

    EXPECT_TRUE(rest.requests.empty());
    EXPECT_EQ(client->stats().invalid, 2u);
}

TEST_F(OkxExecutionClientTest, SpotMarketOrdersAreSizedInTheBaseCurrency) {
    ASSERT_TRUE(engine.submit(make("mkt1", SPOT,
                                   {.client_order_id = *ClientOrderId::from("mkt1"), .type = OrderType::Market, .quantity = Quantity<>(150000, 8),
                                    .time_in_force = TimeInForce::ImmediateOrCancel}),
                              OWNER));
    ASSERT_EQ(rest.requests.size(), 1u);
    EXPECT_EQ(rest.requests[0].body, R"({"instId":"BTC-USDT","tdMode":"cash","clOrdId":"mkt1","side":"buy","ordType":"market","sz":"0.00150000","tgtCcy":"base_ccy"})");
}

TEST_F(OkxExecutionClientTest, ASpotOrderInCashModeIsNoReduceOnlyOne) {
    ASSERT_TRUE(engine.submit(make("sell1", SPOT,
                                   {.client_order_id = *ClientOrderId::from("sell1"), .side = OrderSide::Sell, .type = OrderType::Market,
                                    .quantity = Quantity<>(150000, 8), .time_in_force = TimeInForce::ImmediateOrCancel, .reduce_only = true}),
                              OWNER));
    ASSERT_TRUE(engine.submit(make("swap1", SWAP,
                                   {.client_order_id = *ClientOrderId::from("swap1"), .side = OrderSide::Sell, .type = OrderType::Market,
                                    .quantity = Quantity<>(10, 3), .time_in_force = TimeInForce::ImmediateOrCancel, .reduce_only = true}),
                              OWNER));
    ASSERT_EQ(rest.requests.size(), 2u);
    EXPECT_EQ(rest.requests[0].body.find("reduceOnly"), std::string::npos) << rest.requests[0].body;
    EXPECT_NE(rest.requests[1].body.find(R"("reduceOnly":true)"), std::string::npos) << rest.requests[1].body;
}

class OkxSpotMarginTest: public OkxExecutionClientTest {
protected:
    OkxSpotMarginTest() {
        spot_trade_mode = api::TradeMode::Cross;
    }
};

TEST_F(OkxSpotMarginTest, ASpotOrderOnMarginKeepsReduceOnly) {
    ASSERT_TRUE(engine.submit(make("sell1", SPOT,
                                   {.client_order_id = *ClientOrderId::from("sell1"), .side = OrderSide::Sell, .type = OrderType::Market,
                                    .quantity = Quantity<>(150000, 8), .time_in_force = TimeInForce::ImmediateOrCancel, .reduce_only = true}),
                              OWNER));
    ASSERT_EQ(rest.requests.size(), 1u);
    EXPECT_NE(rest.requests[0].body.find(R"("tdMode":"cross")"), std::string::npos) << rest.requests[0].body;
    EXPECT_NE(rest.requests[0].body.find(R"("reduceOnly":true)"), std::string::npos) << rest.requests[0].body;
}

TEST_F(OkxExecutionClientTest, ModifyAndCancelAreSentAndTheirRefusalsTold) {
    ASSERT_TRUE(engine.submit(swap_buy("abc1"), OWNER));
    rest.answer(0, placed("abc1", "1"));

    ASSERT_TRUE(engine.modify({.client_order_id = *ClientOrderId::from("abc1"), .quantity = Quantity<>(3, 2), .price = Price<>(649000, 1)}));
    ASSERT_EQ(rest.requests.size(), 2u);
    EXPECT_EQ(rest.requests[1].target, api::AMEND_ORDER_PATH);
    EXPECT_EQ(rest.requests[1].body, R"({"instId":"BTC-USDT-SWAP","clOrdId":"abc1","newSz":"3","newPx":"64900.0"})");
    rest.answer(1, failed("abc1", "51503", "Order modification failed as the order has been filled, canceled or does not exist."));
    ASSERT_EQ(failures.size(), 1u);
    EXPECT_EQ(failures[0].request, OrderRequest::modify);
    EXPECT_FALSE(failures[0].outcome_unknown);
    EXPECT_EQ(order("abc1").status(), OrderStatus::Accepted); // as it was

    ASSERT_TRUE(engine.cancel(*ClientOrderId::from("abc1")));
    ASSERT_EQ(rest.requests.size(), 3u);
    EXPECT_EQ(rest.requests[2].target, api::CANCEL_ORDER_PATH);
    EXPECT_EQ(rest.requests[2].body, R"({"instId":"BTC-USDT-SWAP","clOrdId":"abc1"})");
    // Taken: the cancel itself comes with the push.
    rest.answer(2, R"({"code":"0","msg":"","data":[{"clOrdId":"abc1","ordId":"1","sCode":"0","sMsg":"","ts":"1"}]})");
    EXPECT_EQ(failures.size(), 1u);
    EXPECT_EQ(order("abc1").status(), OrderStatus::Accepted);
}

TEST_F(OkxExecutionClientTest, PushesFillTheOrderAndAreTakenOnceWithTheAnswer) {
    ASSERT_TRUE(run_until(context, [&] { return server.received_on(0).size() == 1; }));
    server.send(std::string(LOGIN_OK));
    ASSERT_TRUE(run_until(context, [&] { return server.received_on(0).size() == 2; }));

    ASSERT_TRUE(engine.submit(swap_buy("abc1"), OWNER));
    // The push comes before the answer, which then says nothing new.
    server.send(order_push("abc1", "live"));
    ASSERT_TRUE(run_until(context, [&] { return order("abc1").status() == OrderStatus::Accepted; }));
    rest.answer(0, placed("abc1", "venue-1"));
    EXPECT_EQ(count<scoof::OrderAccepted>(), 1u);

    // A fill of 1 contract is 0.01 BTC.
    server.send(order_push("abc1", "partially_filled", "1"));
    ASSERT_TRUE(run_until(context, [&] { return order("abc1").status() == OrderStatus::PartiallyFilled; }));
    EXPECT_EQ(order("abc1").filled_quantity(), Quantity<>(10, 3));
    EXPECT_EQ(engine.position(*scoof::InstrumentId::from(SWAP))->quantity(), Quantity<>(10, 3));
}

TEST_F(OkxExecutionClientTest, AnAnswerAfterTheClientIsGoneIsDropped) {
    ASSERT_TRUE(engine.submit(swap_buy("abc1"), OWNER));
    auto handler = std::move(rest.handlers[0]);
    listening = {};
    std::destroy_at(&engine); // and the client with it
    handler(scoof::https::HttpsResponse{.status = 200, .body = placed("abc1", "1")});
    std::construct_at(&engine, instruments, clock); // for the fixture to destroy
}

TEST_F(OkxExecutionClientTest, AClientIdInUseIsRejectedLeavingTheOtherOrder) {
    ASSERT_TRUE(run_until(context, [&] { return server.received_on(0).size() == 1; }));
    server.send(std::string(LOGIN_OK));
    ASSERT_TRUE(run_until(context, [&] { return server.received_on(0).size() == 2; }));

    // Placed elsewhere under the same id, and tracked from its push.
    server.send(order_push("abc1", "live"));
    const auto id = *ClientOrderId::from("abc1");
    ASSERT_TRUE(run_until(context, [&] { return client->feed().tracker().order(id) != nullptr; }));

    ASSERT_TRUE(engine.submit(swap_buy("abc1"), OWNER));
    EXPECT_EQ(order("abc1").status(), OrderStatus::Rejected);
    EXPECT_TRUE(rest.requests.empty());
    EXPECT_EQ(client->feed().tracker().order(id)->status(), OrderStatus::Accepted);
}

namespace {
    // A page of the account's funding bills of BTC-USDT-SWAP: each its id, what the balance
    // changed by, and when.
    struct FundingBill final {
        std::string_view id;
        std::string_view change;
        std::chrono::milliseconds ts;
    };

    std::string bills_page(const std::vector<FundingBill>& bills) {
        std::string data;
        for (const FundingBill& bill: bills) {
            data += std::format(R"({}{{"bal":"8694.2179403378290202","balChg":"{}","billId":"{}","ccy":"USDT","clOrdId":"","execType":"",)"
                                R"("fee":"0","fillTime":"{}","from":"","instId":"BTC-USDT-SWAP","instType":"SWAP","interest":"0","mgnMode":"cross",)"
                                R"("notes":"","ordId":"","pnl":"{}","posBal":"0","posBalChg":"0","px":"","subType":"{}","sz":"1","tag":"","to":"",)"
                                R"("tradeId":"","ts":"{}","type":"8"}})",
                                data.empty() ? "" : ",", bill.change, bill.id, bill.ts.count(), bill.change, bill.change.starts_with('-') ? "173" : "174",
                                bill.ts.count());
        }
        return std::format(R"({{"code":"0","msg":"","data":[{}]}})", data);
    }
}

// Funding comes from the account's bills, which the client asks OKX for every 30 ms here.
class OkxFundingPollTest: public OkxExecutionClientTest {
protected:
    OkxFundingPollTest() {
        funding_poll = 30ms;
    }

    // Logs in, and holds 0.01 BTC of the swap, one contract, as OKX's positions say.
    void hold_position() {
        ASSERT_TRUE(run_until(context, [&] { return server.received_on(0).size() == 1; }));
        server.send(std::string(LOGIN_OK));
        ASSERT_TRUE(run_until(context, [&] { return server.received_on(0).size() == 2; }));
        server.send(R"({"arg":{"channel":"positions","instType":"ANY"},"data":[{"adl":"1","availPos":"","avgPx":"65000.0","cTime":"1",)"
                    R"("ccy":"USDT","imr":"","instId":"BTC-USDT-SWAP","instType":"SWAP","interest":"0","last":"65000","lever":"10","liab":"",)"
                    R"("liqPx":"","markPx":"65100.0","margin":"","mgnMode":"cross","mgnRatio":"","mmr":"","notionalUsd":"","pos":"1",)"
                    R"("posCcy":"","posId":"1","posSide":"net","uTime":"3000","upl":"0.1","uplRatio":""}]})");
        ASSERT_TRUE(run_until(context, [&] { return engine.position(swap()) != nullptr; }));
    }

    static scoof::InstrumentId swap() {
        return *scoof::InstrumentId::from(SWAP);
    }

    // The funding the engine's position has had.
    scoof::Money<> funding() const {
        return engine.position(swap())->funding();
    }
};

TEST_F(OkxFundingPollTest, FundingBillsReachTheEnginesPositionOnce) {
    hold_position();
    ASSERT_TRUE(run_until(context, [&] { return rest.requests.size() == 1; }));
    const HttpsRequest& first = rest.requests[0];
    EXPECT_EQ(first.method, HttpMethod::get);
    EXPECT_EQ(first.target, std::format("/api/v5/account/bills?instType=SWAP&type=8&begin={}&limit=100", NOW.count()));
    EXPECT_TRUE(header(first, "OK-ACCESS-SIGN"));

    // Newest first, as OKX gives them; the one from before the client logged in is not its own.
    rest.answer(0, bills_page({{"b2", "-0.0325", NOW + 1000ms}, {"b1", "-5", NOW - 1h}}));
    EXPECT_EQ(funding(), scoof::Money<>(-325, 4));

    // The next asks from the newest bill's time on, which brings that one again.
    ASSERT_TRUE(run_until(context, [&] { return rest.requests.size() == 2; }));
    EXPECT_EQ(rest.requests[1].target, std::format("/api/v5/account/bills?instType=SWAP&type=8&begin={}&limit=100", (NOW + 1000ms).count()));
    rest.answer(1, bills_page({{"b3", "0.01", NOW + 2000ms}, {"b2", "-0.0325", NOW + 1000ms}}));
    EXPECT_EQ(funding(), scoof::Money<>(-225, 4));
    EXPECT_EQ(engine.stats().funding_payments, 2u);

    // A poll that fails is tried again at the next.
    ASSERT_TRUE(run_until(context, [&] { return rest.requests.size() == 3; }));
    rest.lose(2);
    ASSERT_TRUE(run_until(context, [&] { return rest.requests.size() == 4; }));
    EXPECT_EQ(rest.requests[3].target, rest.requests[2].target);
    EXPECT_EQ(client->stats().funding_polls, 2u);
    EXPECT_EQ(client->stats().funding_poll_failures, 1u);
    EXPECT_EQ(client->stats().unhandled, 0u);
}

TEST_F(OkxFundingPollTest, AFullPageHasTheOlderBillsAskedForAfterIt) {
    hold_position();
    ASSERT_TRUE(run_until(context, [&] { return rest.requests.size() == 1; }));
    std::vector<FundingBill> page;
    std::vector<std::string> ids;
    for (int i = 0; i < 100; ++i) {
        ids.push_back(std::format("b{}", 200 - i));
    }
    for (int i = 0; i < 100; ++i) {
        page.push_back({ids[static_cast<std::size_t>(i)], "-0.0001", NOW + std::chrono::milliseconds(200 - i)});
    }
    rest.answer(0, bills_page(page));
    ASSERT_EQ(rest.requests.size(), 2u); // at once: the rest of this poll
    EXPECT_EQ(rest.requests[1].target, std::format("/api/v5/account/bills?instType=SWAP&type=8&begin={}&after=b101&limit=100", NOW.count()));
    EXPECT_EQ(funding().raw(), 0); // none applied until all have come
    rest.answer(1, bills_page({{"b100", "-0.0001", NOW + 100ms}}));
    EXPECT_EQ(funding(), scoof::Money<>(-101, 4));
}
