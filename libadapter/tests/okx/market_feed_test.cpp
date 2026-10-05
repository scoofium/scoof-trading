#include <gtest/gtest.h>

#include <chrono>
#include <optional>
#include <string>
#include <vector>

#include "WsTestServer.h"
#include "common/adapter_test_utils.h"
#include "okx/Endpoints.h"
#include "okx/MarketFeed.h"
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
    using scoof::adapter::okx::MarketFeed;
    using scoof::adapter::okx::MarketFeedConfig;
    using scoof::adapter::test::run_for;
    using scoof::adapter::test::run_until;
    using scoof::https::HttpsResponse;
    using scoof::https::HttpsResult;
    using namespace std::chrono_literals;

    constexpr auto NOW = 42ms; // the clock's every reading

    constexpr std::string_view BBO = R"({"arg":{"channel":"bbo-tbt","instId":"BTC-USDT-SWAP"},
        "data":[{"asks":[["65000.5","3","0","2"]],"bids":[["65000.1","12","0","5"]],"ts":"1700000000000","seqId":1}]})";

    constexpr std::string_view TRADE = R"({"arg":{"channel":"trades-all","instId":"BTC-USDT-SWAP"},
        "data":[{"instId":"BTC-USDT-SWAP","tradeId":"777","px":"65000.2","sz":"2.5","side":"sell","source":"0","ts":"1700000000100"}]})";

    // A closed candle, and the next one still open.
    constexpr std::string_view CANDLES = R"({"arg":{"channel":"candle1m","instId":"BTC-USDT-SWAP"},
        "data":[["1700000040000","65000.0","65010.0","64990.0","65005.0","300","3","195015","1"],
                ["1700000100000","65005.0","65006.0","65004.0","65005.5","10","0.1","6500","0"]]})";

    class OkxMarketFeedTest: public testing::Test {
    protected:
        static void SetUpTestSuite() {
            certificate = scoof::test::make_localhost_certificate();
        }

        MarketFeedConfig config() {
            MarketFeedConfig out;
            out.inst_types = {api::InstType::Swap};
            out.endpoint = [this](scoof::adapter::okx::StreamKind) {
                return scoof::ws::WSEndpoint{.host = "localhost", .port = server.port(), .target = "/ws/v5/public"};
            };
            out.stream.ws.ca_certificates = certificate.cert_pem;
            out.stream.backoff = {.initial = 20ms, .jitter = 0.0};
            out.instrument_retry = {.initial = 20ms, .jitter = 0.0};
            out.clock = [] { return NOW; };
            return out;
        }

        MarketFeed& make() {
            feed.emplace(context,
                         [this](std::string target, FetchHandler handler) {
                             ++fetches;
                             handler(target == api::instruments_target(api::InstType::Swap) ? HttpsResult(HttpsResponse{.status = 200, .body = std::string(data::SWAP_INSTRUMENTS)})
                                                                                            : HttpsResult(HttpsResponse{.status = 404, .body = target}));
                         },
                         instruments, currencies, sizes, config(),
                         scoof::adapter::okx::MarketFeedCallbacks{
                             .on_quote = [this](const QuoteTick& quote) { quotes.push_back(quote); },
                             .on_trade = [this](const TradeTick& trade) { trades.push_back(trade); },
                             .on_bar = [this](const Bar& bar) { bars.push_back(bar); },
                         });
            return *feed;
        }

        // Every frame any connection received, in the order the connections came.
        std::vector<std::string> received() const {
            std::vector<std::string> out;
            for (std::size_t i = 0; i < server.connections(); ++i) {
                for (auto& frame: server.received_on(i)) {
                    out.push_back(std::move(frame));
                }
            }
            return out;
        }

        static inline scoof::test::Certificate certificate;
        scoof::test::WsTestServer server{certificate};
        scoof::io::IOContext context;
        scoof::Instruments instruments;
        scoof::Currencies currencies;
        scoof::adapter::okx::ContractSizes sizes;
        int fetches = 0;
        std::vector<QuoteTick> quotes;
        std::vector<TradeTick> trades;
        std::vector<Bar> bars;
        std::optional<MarketFeed> feed; // last, so it goes first
    };
}

TEST_F(OkxMarketFeedTest, TurnsOkxsPushesIntoTheModelsData) {
    auto& market = make();
    ASSERT_TRUE(market.subscribe_quotes("BTC-USDT-SWAP.OKX"));
    ASSERT_TRUE(market.subscribe_trades("BTC-USDT-SWAP.OKX"));
    ASSERT_TRUE(market.subscribe_bars("BTC-USDT-SWAP.OKX-1-MINUTE-LAST-EXTERNAL"));
    market.start();

    // Quotes on the public stream, trades and candles on the business one.
    ASSERT_TRUE(run_until(context, [&] { return received().size() == 2; }));
    std::vector<std::string> frames = received();
    std::ranges::sort(frames);
    EXPECT_EQ(frames[0], R"({"op":"subscribe","args":[{"channel":"bbo-tbt","instId":"BTC-USDT-SWAP"}]})");
    EXPECT_EQ(frames[1], R"({"op":"subscribe","args":[{"channel":"candle1m","instId":"BTC-USDT-SWAP"},{"channel":"trades-all","instId":"BTC-USDT-SWAP"}]})");

    server.send(std::string(BBO));
    server.send(std::string(TRADE));
    server.send(std::string(CANDLES));
    ASSERT_TRUE(run_until(context, [&] { return !quotes.empty() && !trades.empty() && !bars.empty(); }));

    // Contracts of 0.01 BTC, in BTC.
    const auto& quote = quotes.front();
    EXPECT_EQ(quote.instrument_id().value(), "BTC-USDT-SWAP.OKX");
    EXPECT_EQ(quote.bid(), Price<>(650001, 1));
    EXPECT_EQ(quote.ask(), Price<>(650005, 1));
    EXPECT_EQ(quote.bid_size(), Quantity<>(120, 3));
    EXPECT_EQ(quote.ask_size(), Quantity<>(30, 3));
    EXPECT_EQ(quote.ts_event(), 1700000000000ms);
    EXPECT_EQ(quote.ts_init(), NOW);

    const auto& trade = trades.front();
    EXPECT_EQ(trade.size(), Quantity<>(25, 3));
    EXPECT_EQ(trade.price(), Price<>(650002, 1));
    EXPECT_EQ(trade.aggressor(), scoof::AggressorSide::Seller);
    EXPECT_EQ(trade.trade_id(), "777");

    // Only the closed candle; its volume in BTC, timed when it closed.
    ASSERT_EQ(bars.size(), 1u);
    EXPECT_EQ(bars[0].bar_type().to_string(), "BTC-USDT-SWAP.OKX-1-MINUTE-LAST-EXTERNAL");
    EXPECT_EQ(bars[0].close(), Price<>(650050, 1));
    EXPECT_EQ(bars[0].volume(), Quantity<>(3000, 3));
    EXPECT_EQ(bars[0].ts_event(), 1700000100000ms);

    const auto& stats = market.stats();
    EXPECT_EQ(stats.quotes, 1u);
    EXPECT_EQ(stats.trades, 1u);
    EXPECT_EQ(stats.bars, 1u);
    EXPECT_EQ(stats.unconvertible, 0u);
}

TEST_F(OkxMarketFeedTest, InverseContractsStayContracts) {
    auto& market = make();
    ASSERT_TRUE(market.subscribe_quotes("BTC-USD-SWAP.OKX"));
    market.start();
    ASSERT_TRUE(run_until(context, [&] { return received().size() == 1; }));
    std::string inverse(BBO);
    inverse.replace(inverse.find("BTC-USDT-SWAP"), 13, "BTC-USD-SWAP");
    server.send(inverse);
    ASSERT_TRUE(run_until(context, [&] { return !quotes.empty(); }));
    EXPECT_EQ(quotes.front().bid_size(), Quantity<>(12, 0));
}

TEST_F(OkxMarketFeedTest, RejectsKeysItCannotServe) {
    auto& market = make();
    EXPECT_FALSE(market.subscribe_quotes("BTCUSDT-LINEAR.BYBIT"));
    EXPECT_FALSE(market.subscribe_quotes("not an id"));
    EXPECT_FALSE(market.subscribe_bars("BTC-USDT-SWAP.OKX-1-MINUTE-BID-EXTERNAL"));
    EXPECT_FALSE(market.subscribe_bars("BTC-USDT-SWAP.OKX-7-MINUTE-LAST-EXTERNAL"));
    EXPECT_FALSE(market.subscribe_bars("BTC-USDT-SWAP.OKX-1-MINUTE-LAST-INTERNAL"));
    EXPECT_FALSE(market.unsubscribe_bars("BTC-USDT-SWAP.OKX-1-MINUTE-LAST-EXTERNAL")); // never subscribed
}

TEST_F(OkxMarketFeedTest, CountsWhatItCannotUse) {
    auto& market = make();
    ASSERT_TRUE(market.subscribe_quotes("ETH-USDT-SWAP.OKX")); // not among the instruments loaded
    market.start();
    ASSERT_TRUE(run_until(context, [&] { return received().size() == 1; }));
    std::string eth(BBO);
    eth.replace(eth.find("BTC-USDT-SWAP"), 13, "ETH-USDT-SWAP");
    server.send(eth);
    server.send("not json");
    server.send(R"({"event":"error","code":"60018","msg":"Wrong URL or channel:bbo-tbt","connId":"a4d3ae55"})");
    server.send("pong");
    ASSERT_TRUE(run_until(context, [&] { return market.stats().messages == 4; }));
    EXPECT_EQ(market.stats().unconvertible, 1u);
    EXPECT_EQ(market.stats().unreadable, 1u);
    EXPECT_EQ(market.stats().rejected, 1u);
    EXPECT_TRUE(quotes.empty());
}

TEST_F(OkxMarketFeedTest, UnsubscribesAndConnectsNothingNeedlessly) {
    auto& market = make();
    ASSERT_TRUE(market.subscribe_quotes("BTC-USDT-SWAP.OKX"));
    market.start();
    ASSERT_TRUE(run_until(context, [&] { return received().size() == 1; }));
    ASSERT_TRUE(market.unsubscribe_quotes("BTC-USDT-SWAP.OKX"));
    ASSERT_TRUE(run_until(context, [&] { return received().size() == 2; }));
    EXPECT_EQ(received().back(), R"({"op":"unsubscribe","args":[{"channel":"bbo-tbt","instId":"BTC-USDT-SWAP"}]})");
    // Nothing on the business stream was subscribed: it is not made to unsubscribe.
    ASSERT_TRUE(market.unsubscribe_trades("BTC-USDT-SWAP.OKX"));
    run_for(context, 100ms);
    EXPECT_EQ(server.connections(), 1u);
}
