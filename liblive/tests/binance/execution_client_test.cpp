// Tests for BinanceExecutionClient, under a real ExecutionEngine: the test answers the client's
// REST requests itself, the listen key's among them, and plays Binance's user data stream from a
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
#include <utility>
#include <variant>
#include <vector>

#include "WsTestServer.h"
#include "adapter/binance/protocol/Endpoints.h"
#include "adapter/binance/protocol/trade/TradeRequests.h"
#include "engine/execution/ExecutionEngine.h"
#include "engine/time/ManualClock.h"
#include "live/binance/BinanceExecutionClient.h"
#include "live/binance/details/OrderConverter.h"
#include "model/instrument/CryptoPerpetual.h"
#include "support/adapter_test_utils.h"

namespace {
    namespace api = scoof::binance;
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
    using scoof::live::binance::BinanceExecutionClient;
    using namespace std::chrono_literals;

    constexpr auto NOW = 1'658'384'314'791ms;
    constexpr std::string_view PERP = "BTCUSDT-LINEAR.BINANCE"; // prices at 0.1, sizes at 0.001
    constexpr std::string_view OWNER = "strategy";

    // The target of a request of `path` with `query`, signed at NOW with the test's secret.
    std::string signed_target(const std::string_view path, const std::string_view query = {}) {
        return std::format("{}?{}", path, api::signed_query(query, "the-secret", NOW));
    }

    // An order of BTCUSDT as the REST API answers with it: a limit buy of 0.010 at 65000.0.
    std::string rest_order(const std::string_view client_id, const std::uint64_t order_id, const std::string_view status = "NEW",
                           const std::string_view executed = "0") {
        return std::format(R"({{"orderId":{},"symbol":"BTCUSDT","status":"{}","clientOrderId":"{}","price":"65000.0","avgPrice":"0",)"
                           R"("origQty":"0.010","executedQty":"{}","cumQuote":"0","timeInForce":"GTC","type":"LIMIT","reduceOnly":false,)"
                           R"("closePosition":false,"side":"BUY","positionSide":"BOTH","stopPrice":"0","workingType":"CONTRACT_PRICE",)"
                           R"("priceProtect":false,"origType":"LIMIT","time":500,"updateTime":1672211918471}})",
                           order_id, status, client_id, executed);
    }

    std::string refused(const int code, const std::string_view message) {
        return std::format(R"({{"code":{},"msg":"{}"}})", code, message);
    }

    // An ORDER_TRADE_UPDATE of the same order, executed as `execution`, `last` of it filled by it.
    std::string order_push(const std::string_view client_id, const std::string_view execution, const std::string_view status,
                           const std::string_view last = "0", const std::string_view total = "0") {
        return std::format(R"({{"e":"ORDER_TRADE_UPDATE","E":2001,"T":2000,"o":{{"s":"BTCUSDT","c":"{}","S":"BUY","o":"LIMIT","f":"GTC",)"
                           R"("q":"0.010","p":"65000.0","ap":"0","sp":"0","x":"{}","X":"{}","i":123,"l":"{}","z":"{}","L":"65000.0",)"
                           R"("N":"USDT","n":"0.13","T":1999,"t":{},"m":true,"R":false,"ot":"LIMIT","ps":"BOTH","cp":false,"rp":"0"}}}})",
                           client_id, execution, status, last, total, last == "0" ? 0 : 9);
    }

    // A position of BTCUSDT as GET /fapi/v3/positionRisk lists it: short 0.004 at 65000.0.
    constexpr std::string_view SHORT_POSITION = R"({"symbol":"BTCUSDT","positionSide":"BOTH","positionAmt":"-0.004","entryPrice":"65000.0",)"
                                                R"("breakEvenPrice":"65010.0","markPrice":"64900.0","unRealizedProfit":"0.4","liquidationPrice":"0",)"
                                                R"("marginAsset":"USDT","updateTime":1200})";

    // A fill of the order `order_id` of BTCUSDT as GET /fapi/v1/userTrades lists it: 0.010
    // bought at 65000.0.
    std::string rest_trade(const std::uint64_t order_id) {
        return std::format(R"({{"buyer":true,"commission":"0.26","commissionAsset":"USDT","id":9,"maker":true,"orderId":{},"price":"65000.0",)"
                           R"("qty":"0.010","quoteQty":"650","realizedPnl":"0","side":"BUY","positionSide":"BOTH","symbol":"BTCUSDT","time":1400}})",
                           order_id);
    }

    [[nodiscard]]
    std::optional<std::string> header(const HttpsRequest& request, const std::string_view name) {
        for (const auto& [key, value]: request.headers) {
            if (key == name) {
                return value;
            }
        }
        return std::nullopt;
    }

    // Stands in for Binance's REST host: keeps what it is sent, for the test to answer. The
    // listen key's requests are kept apart, so that the account's are counted from 0.
    struct FakeRest final {
        std::vector<HttpsRequest> requests;
        std::vector<FetchHandler> handlers;
        std::vector<HttpsRequest> key_requests;
        std::vector<FetchHandler> key_handlers;

        scoof::adapter::RestSend send() {
            return [this](HttpsRequest request, FetchHandler handler) {
                const bool key = request.target.starts_with(api::LISTEN_KEY_PATH);
                (key ? key_requests : requests).push_back(std::move(request));
                (key ? key_handlers : handlers).push_back(std::move(handler));
            };
        }

        void answer(const std::size_t index, const std::string_view body, const unsigned status = 200) {
            handlers.at(index)(scoof::https::HttpsResponse{.status = status, .body = std::string(body)});
        }

        void lose(const std::size_t index) {
            handlers.at(index)(std::unexpected(scoof::https::HttpsFailure{.error = std::make_error_code(std::errc::connection_reset)}));
        }

        // The index of the latest request whose target starts with `prefix`, if any.
        [[nodiscard]]
        std::optional<std::size_t> latest(const std::string_view prefix) const {
            for (std::size_t i = requests.size(); i-- > 0;) {
                if (requests[i].target.starts_with(prefix)) {
                    return i;
                }
            }
            return std::nullopt;
        }

        // How many requests' targets start with `prefix`.
        [[nodiscard]]
        std::size_t count(const std::string_view prefix) const {
            return static_cast<std::size_t>(std::ranges::count_if(requests, [&](const HttpsRequest& request) { return request.target.starts_with(prefix); }));
        }

        // Forgets every request of the account, answered or not, for the next to be counted from 0.
        void clear() {
            requests.clear();
            handlers.clear();
        }
    };
}

class BinanceExecutionClientTest: public testing::Test {
protected:
    static void SetUpTestSuite() {
        certificate = scoof::test::make_localhost_certificate();
    }

    // What a test's fixture changes of the client's config.
    virtual void configure(scoof::live::binance::ExecutionClientConfig& /*config*/) {}

    void SetUp() override {
        const auto btc = *scoof::Currency::from(8, "BTC");
        const auto usdt = *scoof::Currency::from(8, "USDT");
        const auto perp = *scoof::InstrumentSpec::from(*scoof::InstrumentId::from(PERP), Price(1, 1), Quantity(1, 3), Quantity(1, 3));
        instruments.add(*scoof::CryptoPerpetual::from(perp, btc, usdt, usdt));
        currencies.add(btc);
        currencies.add(usdt);

        scoof::live::binance::ExecutionClientConfig config;
        config.feed.credentials = {.key = "the-key", .secret = "the-secret"};
        config.feed.endpoint = [this](const std::string_view key) {
            return scoof::ws::WSEndpoint{.host = "localhost", .port = server.port(), .target = "/private/ws/" + std::string(key)};
        };
        config.feed.stream.ws.ca_certificates = certificate.cert_pem;
        config.feed.stream.backoff = {.initial = 20ms, .jitter = 0.0};
        config.feed.clock = [] { return NOW; };
        config.look_up_delays = {}; // as each test says
        config.sync_retry = 10ms;
        config.funding_poll = 0ms; // as each test says
        configure(config);
        auto made = std::make_unique<BinanceExecutionClient>(
            context, rest.send(), instruments, currencies, std::move(config),
            scoof::live::binance::ExecutionClientCallbacks{
                .on_request_failed = [this](const OrderRequestFailure& failure) { failures.push_back(failure); },
                .on_synced = [this](const scoof::live::AccountSync& sync) { syncs.push_back(sync); },
                .on_sync_failed = [this](const std::string_view reason) { sync_failures.emplace_back(reason); },
            });
        client = made.get();
        ASSERT_TRUE(engine.register_client(std::move(made)));
        ASSERT_TRUE(engine.start());
        listening = engine.listen_all({.on_event = [this](const Order&, const OrderEvent& event) { events.push_back(event); }});
    }

    Order make(OrderParams params) {
        return Order::from(spec_of(*instruments.find(PERP)), params, 0ms).value();
    }

    // A good-till-canceled limit buy of 0.010 BTC at 65000.0.
    Order buy(const std::string_view id) {
        return make({.client_order_id = *ClientOrderId::from(id), .type = OrderType::Limit, .quantity = Quantity(10, 3), .price = Price(650000, 1)});
    }

    const Order& order(const std::string_view id) const {
        return *engine.order(*ClientOrderId::from(id));
    }

    template<typename T>
    std::size_t count() const {
        return static_cast<std::size_t>(std::ranges::count_if(events, [](const OrderEvent& event) { return std::holds_alternative<T>(event); }));
    }

    // Answers the `index`th request for a listen key, and waits for the stream's connection.
    void connect(const std::size_t index = 0) {
        ASSERT_TRUE(run_until(context, [&] { return rest.key_requests.size() > index; }));
        rest.key_handlers.at(index)(scoof::https::HttpsResponse{.status = 200, .body = std::format(R"({{"listenKey":"key-{}"}})", index)});
        ASSERT_TRUE(run_until(context, [&] { return server.connections() == index + 1; }));
    }

    // Answers the sync's requests: one-way mode, and the positions, balances and open orders as
    // given.
    void answer_sync(const std::string_view positions = "", const std::string_view balances = "", const std::string_view orders = "") {
        ASSERT_TRUE(run_until(context, [&] {
            return rest.count(api::POSITION_MODE_PATH) + rest.count(api::POSITION_RISK_PATH) + rest.count(api::BALANCE_PATH) + rest.count(api::OPEN_ORDERS_PATH) >= 4;
        }));
        rest.answer(*rest.latest(api::POSITION_MODE_PATH), R"({"dualSidePosition":false})");
        rest.answer(*rest.latest(api::POSITION_RISK_PATH), std::format("[{}]", positions));
        rest.answer(*rest.latest(api::BALANCE_PATH), std::format("[{}]", balances));
        rest.answer(*rest.latest(api::OPEN_ORDERS_PATH), std::format("[{}]", orders));
    }

    // Connects, and syncs an account with nothing in it; the requests are forgotten after.
    void log_in() {
        connect();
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
    BinanceExecutionClient* client = nullptr; // the engine's
};

TEST_F(BinanceExecutionClientTest, SubmitPostsASignedOrderAndTheAnswerAcceptsIt) {
    ASSERT_TRUE(engine.submit(buy("abc-1"), OWNER));

    ASSERT_EQ(rest.requests.size(), 1u);
    const HttpsRequest& request = rest.requests[0];
    EXPECT_EQ(request.method, HttpMethod::post);
    EXPECT_EQ(request.target, signed_target(api::ORDER_PATH, "symbol=BTCUSDT&side=BUY&type=LIMIT&timeInForce=GTC&quantity=0.010&price=65000.0"
                                                             "&newClientOrderId=abc-1"));
    EXPECT_EQ(header(request, "X-MBX-APIKEY"), "the-key");
    EXPECT_EQ(request.target.find("the-secret"), std::string::npos);
    EXPECT_EQ(order("abc-1").status(), OrderStatus::Submitted);

    rest.answer(0, rest_order("abc-1", 1321003749));
    EXPECT_EQ(order("abc-1").status(), OrderStatus::Accepted);
    EXPECT_EQ(order("abc-1").venue_order_id()->value(), "1321003749");
    EXPECT_EQ(count<scoof::OrderAccepted>(), 1u);
    EXPECT_EQ(client->stats().submits, 1u);
}

TEST_F(BinanceExecutionClientTest, AnOrderBinanceRefusesIsRejectedWithItsReason) {
    ASSERT_TRUE(engine.submit(buy("abc1"), OWNER));
    rest.answer(0, refused(-2019, "Margin is insufficient."), 400);
    EXPECT_EQ(order("abc1").status(), OrderStatus::Rejected);
    EXPECT_EQ(order("abc1").reject_reason(), "-2019 Margin is insufficient.");
    EXPECT_TRUE(failures.empty());
    EXPECT_EQ(client->stats().refused, 1u);
}

TEST_F(BinanceExecutionClientTest, AnOrderWhoseAnswerIsLostStaysSubmitted) {
    ASSERT_TRUE(engine.submit(buy("abc1"), OWNER));
    rest.lose(0);
    EXPECT_EQ(order("abc1").status(), OrderStatus::Submitted);
    ASSERT_EQ(failures.size(), 1u);
    EXPECT_EQ(failures[0].request, OrderRequest::submit);
    EXPECT_TRUE(failures[0].outcome_unknown);

    // Binance's timeout says as much, as does an error of its own and an answer that is no JSON.
    ASSERT_TRUE(engine.submit(buy("abc2"), OWNER));
    rest.answer(1, refused(-1007, "Timeout waiting for response from backend server. Send status unknown; execution status unknown."), 408);
    ASSERT_TRUE(engine.submit(buy("abc3"), OWNER));
    rest.answer(2, refused(-1003, "Too busy"), 503);
    ASSERT_TRUE(engine.submit(buy("abc4"), OWNER));
    rest.answer(3, "<html>Bad Gateway</html>", 502);
    EXPECT_EQ(order("abc2").status(), OrderStatus::Submitted);
    EXPECT_EQ(order("abc3").status(), OrderStatus::Submitted);
    EXPECT_EQ(order("abc4").status(), OrderStatus::Submitted);
    EXPECT_EQ(client->stats().unknown, 4u);
}

TEST_F(BinanceExecutionClientTest, StopsAreBinancesStopOrders) {
    ASSERT_TRUE(engine.submit(make({.client_order_id = *ClientOrderId::from("stop1"), .side = OrderSide::Buy, .type = OrderType::StopMarket,
                                    .quantity = Quantity(10, 3), .trigger_price = Price(700000, 1), .time_in_force = TimeInForce::ImmediateOrCancel}),
                              OWNER));
    ASSERT_TRUE(engine.submit(make({.client_order_id = *ClientOrderId::from("stop2"), .side = OrderSide::Sell, .type = OrderType::StopLimit,
                                    .quantity = Quantity(10, 3), .price = Price(590000, 1), .trigger_price = Price(600000, 1), .post_only = true,
                                    .reduce_only = true}),
                              OWNER));
    ASSERT_EQ(rest.requests.size(), 2u);
    EXPECT_EQ(rest.requests[0].target, signed_target(api::ORDER_PATH, "symbol=BTCUSDT&side=BUY&type=STOP_MARKET&quantity=0.010&stopPrice=70000.0"
                                                                      "&newClientOrderId=stop1"));
    EXPECT_EQ(rest.requests[1].target, signed_target(api::ORDER_PATH, "symbol=BTCUSDT&side=SELL&type=STOP&timeInForce=GTX&quantity=0.010&price=59000.0"
                                                                      "&stopPrice=60000.0&reduceOnly=true&newClientOrderId=stop2"));
}

TEST_F(BinanceExecutionClientTest, OrdersBinanceCannotTakeAreRejectedWithoutBeingSent) {
    // An id Binance does not take, and an instrument of another venue.
    ASSERT_TRUE(engine.submit(buy("has space"), OWNER));
    EXPECT_EQ(order("has space").status(), OrderStatus::Rejected);
    EXPECT_TRUE(rest.requests.empty());
    EXPECT_EQ(client->stats().invalid, 1u);

    EXPECT_TRUE(scoof::live::binance::details::valid_client_order_id("x-Ab.1:2/3_4"));
    EXPECT_FALSE(scoof::live::binance::details::valid_client_order_id(std::string(37, 'a')));
}

TEST_F(BinanceExecutionClientTest, ModifyAndCancelAreSentAndTheirRefusalsTold) {
    ASSERT_TRUE(engine.submit(buy("abc1"), OWNER));
    rest.answer(0, rest_order("abc1", 1));

    // Binance takes the quantity and the price both, with the side.
    ASSERT_TRUE(engine.modify({.client_order_id = *ClientOrderId::from("abc1"), .price = Price(649000, 1)}));
    ASSERT_EQ(rest.requests.size(), 2u);
    EXPECT_EQ(rest.requests[1].method, HttpMethod::put);
    EXPECT_EQ(rest.requests[1].target, signed_target(api::ORDER_PATH, "symbol=BTCUSDT&origClientOrderId=abc1&side=BUY&quantity=0.010&price=64900.0"));
    rest.answer(1, refused(-5027, "No need to modify the order."), 400);
    ASSERT_EQ(failures.size(), 1u);
    EXPECT_EQ(failures[0].request, OrderRequest::modify);
    EXPECT_EQ(failures[0].reason, "modify: -5027 No need to modify the order.");
    EXPECT_FALSE(failures[0].outcome_unknown);
    EXPECT_EQ(order("abc1").status(), OrderStatus::Accepted);

    // A trigger price is not sent: Binance modifies limit orders alone.
    ASSERT_TRUE(engine.modify({.client_order_id = *ClientOrderId::from("abc1"), .trigger_price = Price(600000, 1)}));
    EXPECT_EQ(rest.requests.size(), 2u);
    EXPECT_EQ(failures.size(), 2u);

    ASSERT_TRUE(engine.cancel(*ClientOrderId::from("abc1")));
    ASSERT_EQ(rest.requests.size(), 3u);
    EXPECT_EQ(rest.requests[2].method, HttpMethod::delete_);
    EXPECT_EQ(rest.requests[2].target, signed_target(api::ORDER_PATH, "symbol=BTCUSDT&origClientOrderId=abc1"));
    rest.answer(2, rest_order("abc1", 1, "CANCELED"));
    EXPECT_EQ(failures.size(), 2u);
    EXPECT_EQ(order("abc1").status(), OrderStatus::Accepted); // the cancel itself comes with the push
}

TEST_F(BinanceExecutionClientTest, PushesFillTheOrderAndAreTakenOnceWithTheAnswer) {
    log_in();
    ASSERT_TRUE(engine.submit(buy("abc1"), OWNER));
    // The push comes before the answer, which then says nothing new.
    server.send(order_push("abc1", "NEW", "NEW"));
    ASSERT_TRUE(run_until(context, [&] { return order("abc1").status() == OrderStatus::Accepted; }));
    rest.answer(0, rest_order("abc1", 123));
    EXPECT_EQ(count<scoof::OrderAccepted>(), 1u);

    // The push of a trade carries its fill.
    server.send(order_push("abc1", "TRADE", "PARTIALLY_FILLED", "0.004", "0.004"));
    ASSERT_TRUE(run_until(context, [&] { return order("abc1").status() == OrderStatus::PartiallyFilled; }));
    EXPECT_EQ(order("abc1").filled_quantity(), Quantity(4, 3));
    EXPECT_EQ(engine.position(*scoof::InstrumentId::from(PERP))->quantity(), Quantity(4, 3));

    server.send(order_push("abc1", "CANCELED", "CANCELED", "0", "0.004"));
    ASSERT_TRUE(run_until(context, [&] { return order("abc1").status() == OrderStatus::Canceled; }));
}

TEST_F(BinanceExecutionClientTest, ALoginSyncsTheAccountBeforeItIsReady) {
    connect();
    ASSERT_TRUE(run_until(context, [&] { return rest.requests.size() == 4; }));
    EXPECT_FALSE(client->ready());
    EXPECT_EQ(rest.key_requests[0].method, HttpMethod::post);
    for (const HttpsRequest& request: rest.requests) {
        EXPECT_EQ(request.method, HttpMethod::get);
        EXPECT_EQ(header(request, "X-MBX-APIKEY"), "the-key");
    }
    EXPECT_EQ(rest.requests[*rest.latest(api::OPEN_ORDERS_PATH)].target, signed_target(api::OPEN_ORDERS_PATH));

    // A position, a balance, and an order left from before.
    answer_sync(SHORT_POSITION, R"({"asset":"USDT","balance":"1000.5","crossWalletBalance":"1000.5","availableBalance":"900","updateTime":1})",
                rest_order("left-1", 7));
    EXPECT_TRUE(client->ready());
    const scoof::Position* position = engine.position(*scoof::InstrumentId::from(PERP));
    ASSERT_NE(position, nullptr);
    EXPECT_EQ(position->side(), scoof::PositionSide::Short);
    EXPECT_EQ(position->quantity(), Quantity(4, 3));
    ASSERT_EQ(syncs.size(), 1u);
    EXPECT_EQ(syncs[0].positions, 1u);
    EXPECT_EQ(syncs[0].balances, 1u);
    EXPECT_EQ(syncs[0].open_orders, 1u);
    EXPECT_EQ(syncs[0].foreign_orders, 1u);
    EXPECT_EQ(syncs[0].foreign_canceled, 0u);
    EXPECT_EQ(client->feed().tracker().order(*ClientOrderId::from("left-1"))->status(), OrderStatus::Accepted);
    ASSERT_NE(engine.balance("BINANCE", "USDT"), nullptr);
    EXPECT_EQ(engine.balance("BINANCE", "USDT")->total(), scoof::Money(100050000000, 8));
}

TEST_F(BinanceExecutionClientTest, AHedgeModeAccountFailsTheSync) {
    connect();
    ASSERT_TRUE(run_until(context, [&] { return rest.requests.size() == 4; }));
    rest.answer(*rest.latest(api::POSITION_MODE_PATH), R"({"dualSidePosition":true})");
    rest.answer(*rest.latest(api::POSITION_RISK_PATH), "[]");
    rest.answer(*rest.latest(api::BALANCE_PATH), "[]");
    rest.answer(*rest.latest(api::OPEN_ORDERS_PATH), "[]");
    ASSERT_EQ(sync_failures.size(), 1u);
    EXPECT_NE(sync_failures[0].find("hedge mode"), std::string::npos);
    EXPECT_FALSE(client->ready());

    // Tried again, as the mode may be changed meanwhile.
    ASSERT_TRUE(run_until(context, [&] { return rest.count(api::POSITION_MODE_PATH) == 2; }));
    answer_sync();
    EXPECT_TRUE(client->ready());
}

TEST_F(BinanceExecutionClientTest, APositionBinanceNoLongerListsIsReportedFlat) {
    connect();
    answer_sync(SHORT_POSITION);
    const auto id = *scoof::InstrumentId::from(PERP);
    ASSERT_EQ(engine.position(id)->quantity(), Quantity(4, 3));
    rest.clear();

    // Binance lists no position of it on logging in again, which it would were it open: the
    // engine is told it is flat, and finds its own does not match.
    server.drop();
    connect(1);
    answer_sync();
    ASSERT_TRUE(client->ready());
    EXPECT_EQ(syncs[1].positions, 1u);
    EXPECT_EQ(engine.stats().position_mismatches, 1u);
}

TEST_F(BinanceExecutionClientTest, OrdersClosedWhileTheStreamWasDownAreLookedUpWithTheirFills) {
    log_in();
    ASSERT_TRUE(engine.submit(buy("abc1"), OWNER));
    rest.answer(0, rest_order("abc1", 123));
    ASSERT_EQ(order("abc1").status(), OrderStatus::Accepted);
    rest.clear();

    // Filled while the stream was down: the sync on connecting again does not find it open.
    server.drop();
    connect(1);
    answer_sync();
    const std::string asked = signed_target(api::ORDER_PATH, "symbol=BTCUSDT&origClientOrderId=abc1");
    ASSERT_TRUE(run_until(context, [&] { return rest.latest(asked).has_value(); }));
    rest.answer(*rest.latest(asked), rest_order("abc1", 123, "FILLED", "0.010"));

    // Its fills first, which the stream missed.
    const auto fills = rest.latest(signed_target(api::USER_TRADES_PATH, api::user_trades_query("BTCUSDT", 123)));
    ASSERT_TRUE(fills);
    rest.answer(*fills, std::format("[{}]", rest_trade(123)));
    EXPECT_EQ(order("abc1").status(), OrderStatus::Filled);
    EXPECT_EQ(engine.position(*scoof::InstrumentId::from(PERP))->quantity(), Quantity(10, 3));
    ASSERT_EQ(syncs.size(), 2u);
    EXPECT_EQ(syncs[1].looked_up, 1u);
}

TEST_F(BinanceExecutionClientTest, AnAnswerAfterTheClientIsGoneIsDropped) {
    ASSERT_TRUE(engine.submit(buy("abc1"), OWNER));
    auto handler = std::move(rest.handlers[0]);
    listening = {};
    std::destroy_at(&engine); // and the client with it
    handler(scoof::https::HttpsResponse{.status = 200, .body = rest_order("abc1", 1)});
    std::construct_at(&engine, instruments, clock); // for the fixture to destroy
}

namespace {
    // Foreign orders canceled by the sync.
    class BinanceCancelingClientTest: public BinanceExecutionClientTest {
    protected:
        void configure(scoof::live::binance::ExecutionClientConfig& config) override {
            config.cancel_foreign_orders = true;
        }
    };

    // Lost submits looked up at once, twice.
    class BinanceLookingUpClientTest: public BinanceExecutionClientTest {
    protected:
        void configure(scoof::live::binance::ExecutionClientConfig& config) override {
            config.look_up_delays = {1ms, 1ms};
        }
    };

    // The funding asked for at once.
    class BinanceFundingClientTest: public BinanceExecutionClientTest {
    protected:
        void configure(scoof::live::binance::ExecutionClientConfig& config) override {
            config.funding_poll = 5ms;
        }
    };
}

TEST_F(BinanceCancelingClientTest, OrdersLeftFromBeforeAreCanceledByBinancesId) {
    connect();
    answer_sync("", "", rest_order("left-1", 7));
    const std::string cancel = signed_target(api::ORDER_PATH, "symbol=BTCUSDT&orderId=7");
    const auto sent = rest.latest(cancel);
    ASSERT_TRUE(sent);
    EXPECT_EQ(rest.requests[*sent].method, HttpMethod::delete_);
    ASSERT_EQ(syncs.size(), 1u);
    EXPECT_EQ(syncs[0].foreign_canceled, 1u);
}

TEST_F(BinanceLookingUpClientTest, ALostSubmitBinanceHasIsAccepted) {
    log_in();
    ASSERT_TRUE(engine.submit(buy("abc1"), OWNER));
    rest.lose(0);
    const std::string asked = signed_target(api::ORDER_PATH, "symbol=BTCUSDT&origClientOrderId=abc1");
    ASSERT_TRUE(run_until(context, [&] { return rest.latest(asked).has_value(); }));
    EXPECT_EQ(rest.requests[*rest.latest(asked)].method, HttpMethod::get);
    rest.answer(*rest.latest(asked), rest_order("abc1", 123));
    EXPECT_EQ(order("abc1").status(), OrderStatus::Accepted);
    EXPECT_EQ(order("abc1").venue_order_id()->value(), "123");
    EXPECT_EQ(client->stats().look_ups, 1u);
}

TEST_F(BinanceLookingUpClientTest, ALostSubmitBinanceNeverHadIsRejectedAfterTheLastLookUp) {
    log_in();
    ASSERT_TRUE(engine.submit(buy("abc1"), OWNER));
    rest.lose(0);
    const std::string asked = signed_target(api::ORDER_PATH, "symbol=BTCUSDT&origClientOrderId=abc1");
    for (std::size_t attempt = 1; attempt <= 2; ++attempt) {
        ASSERT_TRUE(run_until(context, [&] { return rest.count(asked) == attempt; }));
        rest.answer(*rest.latest(asked), refused(-2013, "Order does not exist."), 400);
        if (attempt == 1) {
            EXPECT_EQ(order("abc1").status(), OrderStatus::Submitted); // asked again
        }
    }
    EXPECT_EQ(order("abc1").status(), OrderStatus::Rejected);
    EXPECT_NE(order("abc1").reject_reason().find("no such order"), std::string_view::npos);
}

TEST_F(BinanceFundingClientTest, FundingIsAskedForAndReachesTheEnginesPosition) {
    connect();
    answer_sync(SHORT_POSITION);
    ASSERT_TRUE(client->ready());

    // Asked for from the first login on; an entry of another symbol is no position's here.
    const std::string asked = signed_target(api::INCOME_PATH, api::income_query(api::FUNDING_FEE, NOW));
    ASSERT_TRUE(run_until(context, [&] { return rest.latest(asked).has_value(); }));
    const std::string incomes = std::format(R"([{{"symbol":"BTCUSDT","incomeType":"FUNDING_FEE","income":"0.13020","asset":"USDT",)"
                                            R"("time":{},"tranId":1,"tradeId":""}},{{"symbol":"ETHUSDT","incomeType":"FUNDING_FEE",)"
                                            R"("income":"-1","asset":"USDT","time":{},"tranId":2,"tradeId":""}}])",
                                            NOW.count() + 10, NOW.count() + 10);
    rest.answer(*rest.latest(asked), incomes);
    const auto id = *scoof::InstrumentId::from(PERP);
    EXPECT_EQ(engine.position(id)->funding(), scoof::Money(13020, 5)); // received
    EXPECT_EQ(engine.stats().funding_payments, 1u);
    EXPECT_EQ(client->stats().funding_polls, 1u);

    // The next poll asks from the newest entry's time, which brings it again: not applied twice.
    const std::string next = signed_target(api::INCOME_PATH, api::income_query(api::FUNDING_FEE, NOW + 10ms));
    ASSERT_TRUE(run_until(context, [&] { return rest.latest(next).has_value(); }));
    rest.answer(*rest.latest(next), incomes);
    EXPECT_EQ(engine.stats().funding_payments, 1u);
    EXPECT_EQ(client->stats().funding_polls, 2u);
}
