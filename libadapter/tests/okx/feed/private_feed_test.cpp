// Tests for OKX's PrivateFeed against a local WebSocket server standing in for OKX's private
// stream.

#include <gtest/gtest.h>

#include <array>
#include <chrono>
#include <optional>
#include <string>
#include <type_traits>
#include <variant>
#include <vector>

#include "WsTestServer.h"
#include "adapter/okx/feed/PrivateFeed.h"
#include "adapter/okx/instrument/InstrumentLoader.h"
#include "adapter/okx/protocol/Endpoints.h"
#include "adapter/okx/protocol/Requests.h"
#include "support/adapter_test_utils.h"
#include "support/okx_test_data.h"

namespace {
    namespace api = scoof::okx;
    namespace data = scoof::adapter::okx::test;
    using scoof::OrderEvent;
    using scoof::PositionSide;
    using scoof::PositionSnapshot;
    using scoof::Quantity;
    using scoof::adapter::okx::PrivateFeed;
    using scoof::adapter::okx::PrivateFeedConfig;
    using scoof::adapter::test::run_for;
    using scoof::adapter::test::run_until;
    using namespace std::chrono_literals;

    constexpr auto NOW = 1'700'000'000'500ms; // the clock's every reading
    constexpr auto SWAP = *scoof::InstrumentId::from("BTC-USDT-SWAP.OKX");

    constexpr std::string_view LOGIN_OK = R"({"event":"login","code":"0","msg":"","connId":"c1"})";
    // OKX answers a refused login with an error, not a login event.
    constexpr std::string_view LOGIN_REFUSED = R"({"event":"error","code":"60009","msg":"Login failed.","connId":"c1"})";
    constexpr std::string_view SUBSCRIBED = R"({"id":"1","event":"subscribe","arg":{"channel":"orders","instType":"ANY"},"connId":"c1"})";
    constexpr std::string_view CONN_COUNT = R"({"event":"channel-conn-count","channel":"orders","connCount":"1","connId":"c1"})";

    // An order of BTC-USDT-SWAP placed elsewhere, with its first fill of 1 contract, 0.01 BTC;
    // the position it made; the account.
    constexpr std::string_view ORDER = R"({"arg":{"channel":"orders","instType":"ANY"},"data":[{"instType":"SWAP","instId":"BTC-USDT-SWAP",
        "ordId":"venue-1","clOrdId":"my1","px":"65000.0","sz":"2","ordType":"limit","side":"buy","posSide":"net","tdMode":"cross",
        "fillPx":"65000.0","tradeId":"t1","fillSz":"1","fillTime":"2000","fillFee":"-0.0325","fillFeeCcy":"USDT","execType":"M",
        "accFillSz":"1","avgPx":"","state":"partially_filled","lever":"","feeCcy":"","fee":"","pnl":"0","uTime":"2000","cTime":"500",
        "reduceOnly":"false"}]})";
    constexpr std::string_view POSITION = R"({"arg":{"channel":"positions","instType":"ANY"},"data":[{"adl":"1","availPos":"",
        "avgPx":"65000.0","cTime":"1","ccy":"USDT","imr":"","instId":"BTC-USDT-SWAP","instType":"SWAP","interest":"0","last":"65000",
        "lever":"10","liab":"","liqPx":"","markPx":"65100.0","margin":"","mgnMode":"cross","mgnRatio":"","mmr":"","notionalUsd":"",
        "pos":"1","posCcy":"","posId":"1","posSide":"net","uTime":"3000","upl":"0.1","uplRatio":""}]})";
    constexpr std::string_view ACCOUNT = R"({"arg":{"channel":"account","uid":"1"},"data":[{"uTime":"1614846244194","totalEq":"100",
        "isoEq":"0","adjEq":"100","ordFroz":"0","imr":"0","mmr":"0","notionalUsd":"0","mgnRatio":"100000",
        "details":[{"cashBal":"100","ccy":"USDT","frozenBal":"0"}]}]})";

    constexpr std::string_view SUBSCRIBE =
        R"({"id":"1","op":"subscribe","args":[{"channel":"account"},{"channel":"orders","instType":"ANY"},{"channel":"positions","instType":"ANY"}]})";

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

    class OkxPrivateFeedTest: public testing::Test {
    protected:
        static void SetUpTestSuite() {
            certificate = scoof::test::make_localhost_certificate();
        }

        void SetUp() override {
            scoof::adapter::okx::InstrumentLoader loader(
                [](std::string, scoof::adapter::FetchHandler handler) {
                    handler(scoof::https::HttpsResponse{.status = 200, .body = std::string(data::SWAP_INSTRUMENTS)});
                },
                instruments, currencies);
            const std::array types{api::InstType::Swap};
            loader.load(types, [](auto outcome) { EXPECT_TRUE(outcome); });
        }

        PrivateFeed& make() {
            PrivateFeedConfig config;
            config.credentials = {.key = "the-key", .secret = "the-secret", .passphrase = "the-phrase"};
            config.endpoint = scoof::ws::WSEndpoint{.host = "localhost", .port = server.port(), .target = "/ws/v5/private"};
            config.stream.ws.ca_certificates = certificate.cert_pem;
            config.stream.backoff = {.initial = 20ms, .jitter = 0.0};
            config.clock = [] { return NOW; };
            feed.emplace(context, instruments, currencies, std::move(config),
                         scoof::adapter::okx::PrivateFeedCallbacks{
                             .on_logged_in = [this] { ++logins; },
                             .on_login_failed = [this](const std::string_view reason) { failure = std::string(reason); },
                             .on_order_event = [this](const OrderEvent& event) { events.push_back(event); },
                             .on_position = [this](const PositionSnapshot& snapshot) { positions.push_back(snapshot); },
                             .on_balances = [this](const api::Account& account) { accounts.push_back(account); },
                         });
            return *feed;
        }

        // Starts the feed and logs it in: the frames of the first connection, then.
        std::vector<std::string> logged_in(PrivateFeed& private_feed) {
            private_feed.start();
            EXPECT_TRUE(run_until(context, [&] { return server.received_on(0).size() == 1; }));
            server.send(std::string(LOGIN_OK));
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
        std::vector<api::Account> accounts;
        std::optional<PrivateFeed> feed; // last, so it goes first
    };
}

TEST_F(OkxPrivateFeedTest, LogsInBeforeSubscribing) {
    auto& private_feed = make();
    const auto frames = logged_in(private_feed);

    // Signed at now, in seconds; the secret itself never goes out.
    EXPECT_EQ(frames[0], api::login("the-key", "the-secret", "the-phrase", 1'700'000'000s));
    EXPECT_EQ(frames[0].find("the-secret"), std::string::npos);
    EXPECT_EQ(frames[1], SUBSCRIBE);
    EXPECT_TRUE(private_feed.connected());
    EXPECT_EQ(logins, 1);
}

TEST_F(OkxPrivateFeedTest, TurnsPushesIntoOrderEventsPositionsAndBalances) {
    auto& private_feed = make();
    logged_in(private_feed);

    server.send(std::string(SUBSCRIBED));
    server.send(std::string(CONN_COUNT));
    server.send(std::string(ORDER));
    server.send(std::string(POSITION));
    server.send(std::string(ACCOUNT));
    ASSERT_TRUE(run_until(context, [&] { return !accounts.empty(); }));

    // Placed elsewhere: adopted when OKX first sends it, its fill with it.
    EXPECT_EQ(kinds(events), (std::vector<std::string>{"submitted", "accepted", "filled"}));
    const auto& fill = std::get<scoof::OrderFilled>(events.back());
    EXPECT_EQ(fill.instrument_id, SWAP);
    EXPECT_EQ(fill.last_quantity, Quantity(10, 3)); // a contract of 0.01 BTC
    EXPECT_EQ(fill.ts_local, NOW);
    ASSERT_EQ(positions.size(), 1u);
    EXPECT_EQ(positions[0].side, PositionSide::Long);
    EXPECT_EQ(positions[0].quantity, Quantity(10, 3));
    ASSERT_EQ(accounts[0].details.size(), 1u);
    EXPECT_EQ(accounts[0].details[0].ccy, "USDT");
    EXPECT_EQ(private_feed.stats().rejected, 0u); // confirmations and counts are no refusals
    EXPECT_EQ(private_feed.stats().unreadable, 0u);
}

TEST_F(OkxPrivateFeedTest, ARefusedLoginStopsTheFeed) {
    auto& private_feed = make();
    private_feed.start();
    ASSERT_TRUE(run_until(context, [&] { return server.received_on(0).size() == 1; }));
    server.send(std::string(LOGIN_REFUSED));
    ASSERT_TRUE(run_until(context, [&] { return failure.has_value(); }));

    EXPECT_EQ(*failure, "Login failed.");
    run_for(context, 100ms); // past the backoff: no reconnecting
    EXPECT_EQ(server.connections(), 1u);
    EXPECT_EQ(server.received_on(0).size(), 1u); // nothing subscribed
    EXPECT_FALSE(private_feed.connected());
    EXPECT_EQ(private_feed.stats().login_failures, 1u);
}

TEST_F(OkxPrivateFeedTest, LogsInAgainOnEveryConnection) {
    auto& private_feed = make();
    logged_in(private_feed);

    server.drop();
    ASSERT_TRUE(run_until(context, [&] { return server.connections() == 2 && server.received_on(1).size() == 1; }));
    EXPECT_EQ(server.received_on(1)[0], api::login("the-key", "the-secret", "the-phrase", 1'700'000'000s));
    server.send(std::string(LOGIN_OK));
    ASSERT_TRUE(run_until(context, [&] { return server.received_on(1).size() == 2; }));
    // Request ids go on counting from the last connection's.
    EXPECT_EQ(server.received_on(1)[1],
              R"({"id":"2","op":"subscribe","args":[{"channel":"account"},{"channel":"orders","instType":"ANY"},{"channel":"positions","instType":"ANY"}]})");
    EXPECT_EQ(logins, 2);
}
