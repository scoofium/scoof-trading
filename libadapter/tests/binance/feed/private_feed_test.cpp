// Tests for Binance's PrivateFeed against a local WebSocket server standing in for its user data
// stream, the REST API's answers about its listen key given by the test.

#include <gtest/gtest.h>

#include <chrono>
#include <deque>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "WsTestServer.h"
#include "adapter/binance/feed/PrivateFeed.h"
#include "adapter/binance/instrument/InstrumentLoader.h"
#include "adapter/binance/protocol/Endpoints.h"
#include "support/adapter_test_utils.h"
#include "support/binance_test_data.h"

namespace {
    namespace api = scoof::binance;
    using scoof::AccountBalance;
    using scoof::OrderEvent;
    using scoof::PositionSide;
    using scoof::PositionSnapshot;
    using scoof::Quantity;
    using scoof::adapter::FetchHandler;
    using scoof::adapter::binance::PrivateFeed;
    using scoof::adapter::binance::PrivateFeedConfig;
    using scoof::adapter::test::BINANCE_EXCHANGE_INFO;
    using scoof::adapter::test::run_for;
    using scoof::adapter::test::run_until;
    using scoof::https::HttpMethod;
    using scoof::https::HttpsRequest;
    using scoof::https::HttpsResponse;
    using namespace std::chrono_literals;

    constexpr auto NOW = 1'700'000'000'500ms; // the clock's every reading
    constexpr auto PERP = *scoof::InstrumentId::from("BTCUSDT-LINEAR.BINANCE");

    constexpr std::string_view KEY_1 = R"({"listenKey":"key-1"})";
    constexpr std::string_view KEY_2 = R"({"listenKey":"key-2"})";
    constexpr std::string_view KEY_REFUSED = R"({"code":-2015,"msg":"Invalid API-key, IP, or permissions for action."})";
    constexpr std::string_view KEY_UNKNOWN = R"({"code":-1125,"msg":"This listenKey does not exist."})";

    // An order of BTCUSDT placed elsewhere, with its first fill of 0.001 BTC; then the position
    // and balance it made.
    constexpr std::string_view ORDER = R"({"e":"ORDER_TRADE_UPDATE","E":2001,"T":2000,"o":{"s":"BTCUSDT","c":"web-1","S":"BUY",
        "o":"LIMIT","f":"GTC","q":"0.002","p":"65000.0","ap":"65000.0","sp":"0","x":"TRADE","X":"PARTIALLY_FILLED","i":77,
        "l":"0.001","z":"0.001","L":"65000.0","N":"USDT","n":"0.013","T":1999,"t":5,"m":true,"R":false,"ot":"LIMIT","ps":"BOTH",
        "cp":false,"rp":"0"}})";
    constexpr std::string_view ACCOUNT = R"({"e":"ACCOUNT_UPDATE","E":2002,"T":2000,"a":{"m":"ORDER",
        "B":[{"a":"USDT","wb":"1000.5","cw":"1000.5","bc":"0"}],
        "P":[{"s":"BTCUSDT","pa":"0.001","ep":"65000.0","bep":"65001.0","cr":"0","up":"0.1","mt":"cross","iw":"0","ps":"BOTH"}]}})";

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

    class BinancePrivateFeedTest: public testing::Test {
    protected:
        static void SetUpTestSuite() {
            certificate = scoof::test::make_localhost_certificate();
        }

        void SetUp() override {
            scoof::adapter::binance::InstrumentLoader loader(
                [](std::string, FetchHandler handler) {
                    handler(HttpsResponse{.status = 200, .body = std::string(BINANCE_EXCHANGE_INFO)});
                },
                instruments, currencies);
            loader.load([](auto outcome) { EXPECT_TRUE(outcome); });
        }

        PrivateFeed& make(const std::chrono::milliseconds keepalive = std::chrono::minutes(30)) {
            PrivateFeedConfig config;
            config.credentials = {.key = "the-key", .secret = "the-secret"};
            config.endpoint = [this](const std::string_view listen_key) {
                keys.emplace_back(listen_key);
                return scoof::ws::WSEndpoint{.host = "localhost", .port = server.port(), .target = "/private/ws/" + std::string(listen_key)};
            };
            config.keepalive = keepalive;
            config.stream.ws.ca_certificates = certificate.cert_pem;
            config.stream.backoff = {.initial = 20ms, .jitter = 0.0};
            config.clock = [] { return NOW; };
            feed.emplace(
                context,
                [this](HttpsRequest request, FetchHandler handler) {
                    requests.push_back(std::move(request));
                    pending.push_back(std::move(handler));
                },
                instruments, currencies, std::move(config),
                scoof::adapter::binance::PrivateFeedCallbacks{
                    .on_logged_in = [this] { ++logins; },
                    .on_login_failed = [this](const std::string_view reason) { failure = std::string(reason); },
                    .on_order_event = [this](const OrderEvent& event) { events.push_back(event); },
                    .on_position = [this](const PositionSnapshot& snapshot) { positions.push_back(snapshot); },
                    .on_balances = [this](const api::AccountUpdate& update) { accounts.push_back(update); },
                    .on_account_balances = [this](const std::span<const AccountBalance> balances) {
                        account_balances.insert(account_balances.end(), balances.begin(), balances.end());
                    },
                });
            return *feed;
        }

        // Answers the oldest request yet to be with `body`.
        void answer(const std::string_view body, const unsigned status = 200) {
            ASSERT_TRUE(run_until(context, [&] { return !pending.empty(); }));
            auto handler = std::move(pending.front());
            pending.pop_front();
            handler(HttpsResponse{.status = status, .body = std::string(body)});
        }

        // Starts the feed and connects it with key-1.
        void connected(PrivateFeed& private_feed) {
            private_feed.start();
            answer(KEY_1);
            ASSERT_TRUE(run_until(context, [&] { return private_feed.connected() && server.connections() == 1; }));
        }

        static inline scoof::test::Certificate certificate;
        scoof::test::WsTestServer server{certificate};
        scoof::io::IOContext context;
        scoof::Instruments instruments;
        scoof::Currencies currencies;
        std::vector<HttpsRequest> requests;
        std::deque<FetchHandler> pending;
        std::vector<std::string> keys;
        int logins = 0;
        std::optional<std::string> failure;
        std::vector<OrderEvent> events;
        std::vector<PositionSnapshot> positions;
        std::vector<api::AccountUpdate> accounts;
        std::vector<AccountBalance> account_balances;
        std::optional<PrivateFeed> feed; // last, so it goes first
    };
}

TEST_F(BinancePrivateFeedTest, ConnectsToTheStreamOfTheListenKeyItAsksFor) {
    auto& private_feed = make();
    connected(private_feed);

    ASSERT_EQ(requests.size(), 1u);
    EXPECT_EQ(requests[0].method, HttpMethod::post);
    EXPECT_EQ(requests[0].target, api::LISTEN_KEY_PATH);
    ASSERT_EQ(requests[0].headers.size(), 1u);
    EXPECT_EQ(requests[0].headers[0].name, "X-MBX-APIKEY");
    EXPECT_EQ(requests[0].headers[0].value, "the-key");
    EXPECT_EQ(keys, std::vector<std::string>{"key-1"});
    EXPECT_EQ(logins, 1);
    EXPECT_EQ(private_feed.stats().logins, 1u);
    // Nothing is sent on the stream: it has no login, and no subscriptions.
    run_for(context, 50ms);
    EXPECT_TRUE(server.received_on(0).empty());
}

TEST_F(BinancePrivateFeedTest, HandsOnOrdersPositionsAndBalances) {
    auto& private_feed = make();
    connected(private_feed);

    server.send(std::string(ORDER));
    ASSERT_TRUE(run_until(context, [&] { return events.size() == 3; }));
    EXPECT_EQ(kinds(events), (std::vector<std::string>{"submitted", "accepted", "filled"}));
    const auto& fill = std::get<scoof::OrderFilled>(events[2]);
    EXPECT_EQ(fill.instrument_id, PERP);
    EXPECT_EQ(fill.last_quantity, Quantity(1, 3));
    EXPECT_EQ(fill.ts_local, NOW);

    server.send(std::string(ACCOUNT));
    ASSERT_TRUE(run_until(context, [&] { return accounts.size() == 1; }));
    ASSERT_EQ(positions.size(), 1u);
    EXPECT_EQ(positions[0].instrument_id, PERP);
    EXPECT_EQ(positions[0].side, PositionSide::Long);
    EXPECT_EQ(positions[0].quantity, Quantity(1, 3));
    EXPECT_EQ(positions[0].ts_venue, scoof::VenueTime(2000ms));
    ASSERT_EQ(account_balances.size(), 1u);
    EXPECT_EQ(account_balances[0].currency().symbol(), "USDT");
    EXPECT_EQ(accounts[0].reason, "ORDER");

    const auto& stats = private_feed.stats();
    EXPECT_EQ(stats.messages, 2u);
    EXPECT_EQ(stats.order_events, 3u);
    EXPECT_EQ(stats.positions, 1u);
    EXPECT_EQ(stats.balances, 1u);
    EXPECT_EQ(private_feed.tracker().position(PERP)->quantity(), Quantity(1, 3));
}

TEST_F(BinancePrivateFeedTest, ARefusedKeyStopsTheFeed) {
    auto& private_feed = make();
    private_feed.start();
    answer(KEY_REFUSED, 401);
    ASSERT_TRUE(failure);
    EXPECT_EQ(*failure, "Invalid API-key, IP, or permissions for action.");
    EXPECT_EQ(private_feed.stats().login_failures, 1u);

    // Not asked again, nor connected.
    run_for(context, 100ms);
    EXPECT_EQ(requests.size(), 1u);
    EXPECT_EQ(server.connections(), 0u);
    EXPECT_FALSE(private_feed.connected());

    // Until started again.
    private_feed.start();
    answer(KEY_1);
    ASSERT_TRUE(run_until(context, [&] { return private_feed.connected(); }));
}

TEST_F(BinancePrivateFeedTest, AKeyNotGottenIsAskedForAgain) {
    auto& private_feed = make();
    private_feed.start();
    ASSERT_TRUE(run_until(context, [&] { return !pending.empty(); }));
    auto handler = std::move(pending.front());
    pending.pop_front();
    handler(std::unexpected(scoof::https::HttpsFailure{.error = std::make_error_code(std::errc::connection_refused)}));
    answer(R"({"code":-1003,"msg":"Too many requests."})", 429);
    answer("<html>Bad gateway</html>", 502);
    answer(KEY_1);
    ASSERT_TRUE(run_until(context, [&] { return private_feed.connected(); }));
    EXPECT_EQ(requests.size(), 4u);
    EXPECT_FALSE(failure);
}

TEST_F(BinancePrivateFeedTest, AnExpiredKeyIsReplacedByANewOne) {
    auto& private_feed = make();
    connected(private_feed);

    // Of a key before this one: nothing to do.
    server.send(R"({"e":"listenKeyExpired","E":1576653824250,"listenKey":"key-0"})");
    run_for(context, 50ms);
    EXPECT_EQ(requests.size(), 1u);

    server.send(R"({"e":"listenKeyExpired","E":1576653824250,"listenKey":"key-1"})");
    answer(KEY_2);
    ASSERT_TRUE(run_until(context, [&] { return private_feed.connected() && server.connections() == 2; }));
    EXPECT_EQ(keys, (std::vector<std::string>{"key-1", "key-2"}));
    EXPECT_EQ(logins, 2);
}

TEST_F(BinancePrivateFeedTest, KeepsTheKeyAliveWhileConnected) {
    auto& private_feed = make(30ms);
    connected(private_feed);

    ASSERT_TRUE(run_until(context, [&] { return requests.size() == 2; }));
    EXPECT_EQ(requests[1].method, HttpMethod::put);
    EXPECT_EQ(requests[1].target, api::LISTEN_KEY_PATH);
    EXPECT_EQ(requests[1].headers[0].value, "the-key");
    answer(KEY_1);

    // A key Binance no longer has: its stream is of no use, so connect anew.
    ASSERT_TRUE(run_until(context, [&] { return requests.size() == 3; }));
    answer(KEY_UNKNOWN, 400);
    ASSERT_TRUE(run_until(context, [&] { return requests.size() == 4; }));
    EXPECT_EQ(requests[3].method, HttpMethod::post);
    answer(KEY_2);
    ASSERT_TRUE(run_until(context, [&] { return server.connections() == 2 && private_feed.connected(); }));

    // Stopped, it keeps nothing alive.
    private_feed.stop();
    const auto asked = requests.size();
    run_for(context, 100ms);
    EXPECT_EQ(requests.size(), asked);
}
