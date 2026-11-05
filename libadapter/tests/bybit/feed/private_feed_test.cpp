// Tests for Bybit's PrivateFeed against a local WebSocket server standing in for Bybit's
// private stream.

#include <gtest/gtest.h>

#include <chrono>
#include <optional>
#include <span>
#include <string>
#include <type_traits>
#include <variant>
#include <vector>

#include "WsTestServer.h"
#include "adapter/bybit/feed/PrivateFeed.h"
#include "model/instrument/CryptoPerpetual.h"
#include "protocol/bybit/Requests.h"
#include "support/adapter_test_utils.h"

namespace {
    namespace api = scoof::bybit;
    using scoof::OrderEvent;
    using scoof::PositionSide;
    using scoof::PositionSnapshot;
    using scoof::Price;
    using scoof::Quantity;
    using scoof::adapter::bybit::PrivateFeed;
    using scoof::adapter::bybit::PrivateFeedConfig;
    using scoof::adapter::test::run_for;
    using scoof::adapter::test::run_until;
    using namespace std::chrono_literals;

    constexpr auto NOW = 1'700'000'000'000ms; // the clock's every reading
    constexpr auto LINEAR = *scoof::InstrumentId::from("BTCUSDT-LINEAR.BYBIT");

    constexpr std::string_view AUTH_OK = R"({"success":true,"ret_msg":"","op":"auth","conn_id":"c1"})";
    constexpr std::string_view AUTH_REFUSED = R"({"success":false,"ret_msg":"Invalid apikey","op":"auth","conn_id":"c1"})";

    // An order of BTCUSDT placed elsewhere, new; its first fill; the position it made; a wallet.
    constexpr std::string_view ORDER = R"({"id":"1","topic":"order","creationTime":1,"data":[{"symbol":"BTCUSDT","orderId":"venue-1",
        "side":"Buy","orderType":"Limit","cancelType":"UNKNOWN","price":"65000.00","qty":"0.010","orderIv":"","timeInForce":"GTC",
        "orderStatus":"New","orderLinkId":"my-1","lastPriceOnCreated":"","reduceOnly":false,"leavesQty":"","leavesValue":"",
        "cumExecQty":"0","cumExecValue":"","avgPrice":"","blockTradeId":"","positionIdx":0,"cumExecFee":"","closedPnl":"0",
        "createdTime":"500","updatedTime":"1000","rejectReason":"EC_NoError","stopOrderType":"","tpslMode":"","triggerPrice":"",
        "takeProfit":"","stopLoss":"","category":"linear","placeType":"","smpType":"None"}]})";
    constexpr std::string_view EXECUTION = R"({"topic":"execution","creationTime":1,"data":[{"category":"linear","symbol":"BTCUSDT",
        "execFee":"0.143","execId":"trade-1","execPrice":"65000.00","execQty":"0.004","execType":"Trade","isMaker":true,
        "orderId":"venue-1","orderLinkId":"my-1","side":"Buy","execTime":"2000","seq":1}]})";
    constexpr std::string_view POSITION = R"({"id":"1","topic":"position","creationTime":1,"data":[{"positionIdx":0,"tradeMode":0,
        "riskId":1,"riskLimitValue":"2000000","symbol":"BTCUSDT","side":"Buy","size":"0.004","entryPrice":"65000.00","leverage":"10",
        "positionValue":"0","positionBalance":"0","markPrice":"65100.00","positionIM":"0","positionMM":"0","takeProfit":"0",
        "stopLoss":"0","trailingStop":"0","unrealisedPnl":"0","cumRealisedPnl":"0","curRealisedPnl":"0","createdTime":"1",
        "updatedTime":"3000","tpslMode":"Full","liqPrice":"","bustPrice":"","category":"linear","positionStatus":"Normal",
        "adlRankIndicator":0,"autoAddMargin":0,"leverageSysUpdatedTime":"","mmrSysUpdatedTime":"","seq":1,"isReduceOnly":false}]})";
    // The funding the position of 0.004 paid, eight hours in, at a mark of 65100.00.
    constexpr std::string_view FUNDING = R"({"topic":"execution","creationTime":1,"data":[{"category":"linear","symbol":"BTCUSDT",
        "execFee":"0.13020","execId":"funding-1","execPrice":"65100.00","execQty":"0.004","execType":"Funding","execValue":"260.4",
        "feeRate":"0.0005","isMaker":false,"orderId":"","orderLinkId":"","side":"Buy","execTime":"28800000","seq":2}]})";
    constexpr std::string_view WALLET = R"({"id":"x","topic":"wallet","creationTime":1,"data":[{"accountType":"UNIFIED",
        "coin":[{"coin":"USDT","walletBalance":"100.5","locked":"0"}]}]})";

    // What each of `events` is, in a word.
    std::vector<std::string> kinds(const std::vector<OrderEvent>& events) {
        std::vector<std::string> out;
        for (const auto& event: events) {
            out.push_back(std::visit(
                []<typename E>(const E&) -> std::string {
                    if constexpr (std::is_same_v<E, scoof::OrderSubmitted>) return "submitted";
                    else if constexpr (std::is_same_v<E, scoof::OrderAccepted>) return "accepted";
                    else if constexpr (std::is_same_v<E, scoof::OrderFilled>) return "filled";
                    else return "other";
                },
                event));
        }
        return out;
    }

    class BybitPrivateFeedTest: public testing::Test {
    protected:
        static void SetUpTestSuite() {
            certificate = scoof::test::make_localhost_certificate();
        }

        void SetUp() override {
            const auto spec = *scoof::InstrumentSpec::from(LINEAR, Price<>(10, 2), Quantity<>(1, 3), Quantity<>(1, 3));
            const auto usdt = *scoof::Currency::from(8, "USDT");
            instruments.add(*scoof::CryptoPerpetual::from(spec, *scoof::Currency::from(8, "BTC"), usdt, usdt, false));
            currencies.add(usdt);
        }

        PrivateFeed& make() {
            PrivateFeedConfig config;
            config.credentials = {.key = "the-key", .secret = "the-secret"};
            config.endpoint = scoof::ws::WSEndpoint{.host = "localhost", .port = server.port(), .target = "/v5/private"};
            config.stream.ws.ca_certificates = certificate.cert_pem;
            config.stream.backoff = {.initial = 20ms, .jitter = 0.0};
            config.clock = [] { return NOW; };
            feed.emplace(context, instruments, currencies, std::move(config),
                         scoof::adapter::bybit::PrivateFeedCallbacks{
                             .on_logged_in = [this] { ++logins; },
                             .on_login_failed = [this](const std::string_view reason) { failure = std::string(reason); },
                             .on_order_event = [this](const OrderEvent& event) { events.push_back(event); },
                             .on_position = [this](const PositionSnapshot& snapshot) { positions.push_back(snapshot); },
                             .on_funding = [this](const scoof::FundingPayment& payment) { payments.push_back(payment); },
                             .on_balances = [this](const api::Wallet& wallet) { wallets.push_back(wallet); },
                             .on_account_balances = [this](const std::span<const scoof::AccountBalance> taken) { balances.assign(taken.begin(), taken.end()); },
                         });
            return *feed;
        }

        // Starts the feed and logs it in: the frames of the first connection, then.
        std::vector<std::string> logged_in(PrivateFeed& private_feed) {
            private_feed.start();
            EXPECT_TRUE(run_until(context, [&] { return server.received_on(0).size() == 1; }));
            server.send(std::string(AUTH_OK));
            EXPECT_TRUE(run_until(context, [&] { return server.received_on(0).size() == 2; }));
            return server.received_on(0);
        }

        static inline scoof::test::Certificate certificate;
        scoof::test::WsTestServer server{certificate};
        scoof::io::IOContext context;
        scoof::Instruments instruments;
        scoof::Currencies currencies;
        int logins = 0;
        std::optional<std::string> failure;
        std::vector<OrderEvent> events;
        std::vector<PositionSnapshot> positions;
        std::vector<scoof::FundingPayment> payments;
        std::vector<api::Wallet> wallets;
        std::vector<scoof::AccountBalance> balances;
        std::optional<PrivateFeed> feed; // last, so it goes first
    };
}

TEST_F(BybitPrivateFeedTest, LogsInBeforeSubscribing) {
    auto& private_feed = make();
    const auto frames = logged_in(private_feed);

    // Signed, valid for 10 seconds from now; the secret itself never goes out.
    EXPECT_EQ(frames[0], api::auth("the-key", "the-secret", NOW + 10s));
    EXPECT_EQ(frames[0].find("the-secret"), std::string::npos);
    EXPECT_EQ(frames[1], R"({"req_id":"1","op":"subscribe","args":["execution","order","position","wallet"]})");
    EXPECT_TRUE(private_feed.connected());
    EXPECT_EQ(logins, 1);
    EXPECT_EQ(private_feed.stats().logins, 1u);
}

TEST_F(BybitPrivateFeedTest, TurnsPushesIntoOrderEventsPositionsAndBalances) {
    auto& private_feed = make();
    static_cast<void>(logged_in(private_feed));

    server.send(std::string(ORDER));
    server.send(std::string(EXECUTION));
    server.send(std::string(POSITION));
    server.send(std::string(WALLET));
    ASSERT_TRUE(run_until(context, [&] { return !wallets.empty(); }));

    // Placed elsewhere: adopted when Bybit first sends it.
    EXPECT_EQ(kinds(events), (std::vector<std::string>{"submitted", "accepted", "filled"}));
    const auto& fill = std::get<scoof::OrderFilled>(events.back());
    EXPECT_EQ(fill.instrument_id, LINEAR);
    EXPECT_EQ(fill.last_quantity, Quantity<>(4, 3));
    EXPECT_EQ(fill.ts_local, NOW);
    ASSERT_EQ(positions.size(), 1u);
    EXPECT_EQ(positions[0].side, PositionSide::Long);
    EXPECT_EQ(positions[0].quantity, Quantity<>(4, 3));
    EXPECT_EQ(wallets[0].account_type, "UNIFIED");
    ASSERT_EQ(balances.size(), 1u);
    EXPECT_EQ(balances[0].total(), scoof::Money<>(10050000000, 8));
    EXPECT_EQ(private_feed.tracker().order(*scoof::ClientOrderId::from("my-1"))->filled_quantity(), Quantity<>(4, 3));
    EXPECT_EQ(private_feed.stats().order_events, 3u);
    EXPECT_EQ(private_feed.stats().unreadable, 0u);
}

TEST_F(BybitPrivateFeedTest, ARefusedLoginStopsTheFeed) {
    auto& private_feed = make();
    private_feed.start();
    ASSERT_TRUE(run_until(context, [&] { return server.received_on(0).size() == 1; }));
    server.send(std::string(AUTH_REFUSED));
    ASSERT_TRUE(run_until(context, [&] { return failure.has_value(); }));

    EXPECT_EQ(*failure, "Invalid apikey");
    run_for(context, 100ms); // past the backoff: no reconnecting
    EXPECT_EQ(server.connections(), 1u);
    EXPECT_EQ(server.received_on(0).size(), 1u); // nothing subscribed
    EXPECT_FALSE(private_feed.connected());
    EXPECT_EQ(logins, 0);
    EXPECT_EQ(private_feed.stats().login_failures, 1u);
}

TEST_F(BybitPrivateFeedTest, LogsInAgainOnEveryConnection) {
    auto& private_feed = make();
    static_cast<void>(logged_in(private_feed));

    server.drop();
    ASSERT_TRUE(run_until(context, [&] { return server.connections() == 2 && server.received_on(1).size() == 1; }));
    EXPECT_EQ(server.received_on(1)[0], api::auth("the-key", "the-secret", NOW + 10s));
    server.send(std::string(AUTH_OK));
    ASSERT_TRUE(run_until(context, [&] { return server.received_on(1).size() == 2; }));
    // Request ids go on counting from the last connection's.
    EXPECT_EQ(server.received_on(1)[1], R"({"req_id":"2","op":"subscribe","args":["execution","order","position","wallet"]})");
    EXPECT_EQ(logins, 2);
    EXPECT_EQ(private_feed.stats().disconnects, 1u);
}

TEST_F(BybitPrivateFeedTest, FundingIsAPaymentNotAnOrderEvent) {
    auto& private_feed = make();
    static_cast<void>(logged_in(private_feed));

    server.send(std::string(ORDER));
    server.send(std::string(EXECUTION)); // a long of 0.004
    server.send(std::string(FUNDING));
    ASSERT_TRUE(run_until(context, [&] { return !payments.empty(); }));

    EXPECT_EQ(kinds(events), (std::vector<std::string>{"submitted", "accepted", "filled"}));
    EXPECT_EQ(payments[0].instrument_id, LINEAR);
    EXPECT_EQ(payments[0].amount, scoof::Money<>(-13020, 5));
    EXPECT_EQ(payments[0].ts_venue, std::chrono::milliseconds(28'800'000));
    EXPECT_EQ(private_feed.tracker().position(LINEAR)->funding(), scoof::Money<>(-13020, 5));
    EXPECT_EQ(private_feed.stats().funding, 1u);
    EXPECT_EQ(private_feed.stats().order_events, 3u);
}
