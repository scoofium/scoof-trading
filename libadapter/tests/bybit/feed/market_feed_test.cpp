#include <gtest/gtest.h>

#include <chrono>
#include <format>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "WsTestServer.h"
#include "adapter/bybit/feed/MarketFeed.h"
#include "adapter/bybit/protocol/Endpoints.h"
#include "model/book/OrderBook.h"
#include "support/adapter_test_utils.h"
#include "support/recorded_outage.h"

namespace {
    namespace api = scoof::bybit;
    using scoof::Bar;
    using scoof::FundingRate;
    using scoof::Liquidation;
    using scoof::PositionSide;
    using scoof::BookSide;
    using scoof::OrderBookDeltas;
    using scoof::Price;
    using scoof::Quantity;
    using scoof::QuoteTick;
    using scoof::TradeTick;
    using scoof::adapter::FeedData;
    using scoof::adapter::FeedOutage;
    using scoof::adapter::FeedSubscription;
    using scoof::adapter::FetchHandler;
    using scoof::adapter::bybit::InstrumentLoadError;
    using scoof::adapter::bybit::MarketFeed;
    using scoof::adapter::bybit::MarketFeedConfig;
    using scoof::adapter::test::run_for;
    using scoof::adapter::test::RecordedOutage;
    using scoof::adapter::test::run_until;
    using scoof::https::HttpsResponse;
    using scoof::https::HttpsResult;
    using namespace std::chrono_literals;

    constexpr auto NOW = 42ms; // the clock's every reading

    // BTCUSDT-LINEAR: prices at 0.10, sizes at 0.001.
    constexpr std::string_view INSTRUMENTS = R"({"retCode":0,"retMsg":"OK","result":{"category":"linear","list":[
        {"symbol":"BTCUSDT","contractType":"LinearPerpetual","status":"Trading","baseCoin":"BTC","quoteCoin":"USDT",
         "priceFilter":{"tickSize":"0.10"},"lotSizeFilter":{"maxOrderQty":"1190.000","minOrderQty":"0.001","qtyStep":"0.001"},
         "settleCoin":"USDT"}],"nextPageCursor":""},"time":1})";

    constexpr std::string_view BOOK = R"({"topic":"orderbook.1.BTCUSDT","type":"snapshot","ts":1672304484978,
        "data":{"s":"BTCUSDT","b":[["16493.5","0.006"]],"a":[["16611.0","0.029"]],"u":18521288,"seq":7961638724},"cts":1672304484976})";

    constexpr std::string_view TRADE = R"({"topic":"publicTrade.BTCUSDT","type":"snapshot","ts":1672304486868,
        "data":[{"T":1672304486865,"s":"BTCUSDT","S":"Sell","v":"0.001","p":"16578.5","L":"PlusTick","i":"20f43950-d8dd-5b31-9112-a178eb6023af","BT":false}]})";

    constexpr std::string_view KLINE = R"({"topic":"kline.1.BTCUSDT","type":"snapshot","ts":1672324988882,
        "data":[{"start":1672324800000,"end":1672324859999,"interval":"1","open":"16649.5","close":"16677","high":"16677","low":"16608",
                 "volume":"2.081","turnover":"34666.4005","confirm":true,"timestamp":1672324988882}]})";

    // Two positions liquidated: a long, then a short, the second finer than the tick.
    constexpr std::string_view LIQUIDATIONS = R"({"topic":"allLiquidation.BTCUSDT","type":"snapshot","ts":1794063706848,
        "data":[{"T":1794063706448,"s":"BTCUSDT","S":"Buy","v":"0.025","p":"101234.5"},
                {"T":1794063706500,"s":"BTCUSDT","S":"Sell","v":"0.010","p":"101300.555"}]})";

    class MarketFeedTest: public testing::Test {
    protected:
        static void SetUpTestSuite() {
            certificate = scoof::test::make_localhost_certificate();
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
            out.book_depth = book_depth;
            return out;
        }

        // Answers instrument requests with INSTRUMENTS, or with HTTP 500 while `failing`; while
        // `holding`, only when release() is called.
        scoof::adapter::RestFetch fetch() {
            return [this](std::string, FetchHandler handler) {
                ++fetches;
                if (holding) {
                    held.push_back(std::move(handler));
                    return;
                }
                answer(handler);
            };
        }

        void answer(FetchHandler& handler) const {
            handler(failing ? HttpsResult(HttpsResponse{.status = 500, .body = "down"}) : HttpsResult(HttpsResponse{.status = 200, .body = std::string(INSTRUMENTS)}));
        }

        void release() {
            auto pending = std::move(held);
            held.clear();
            for (auto& handler: pending) {
                answer(handler);
            }
        }

        MarketFeed& make() {
            feed.emplace(context, fetch(), instruments, currencies, config(), scoof::adapter::bybit::MarketFeedCallbacks{
                .on_quote = [this](const QuoteTick& quote) { quotes.push_back(quote); },
                .on_trade = [this](const TradeTick& trade) { trades.push_back(trade); },
                .on_bar = [this](const Bar& bar) { bars.push_back(bar); },
                .on_book = [this](const OrderBookDeltas& deltas) { books.push_back(deltas); },
                .on_funding = [this](const FundingRate& funding) { funding_rates.push_back(funding); },
                .on_liquidation = [this](const Liquidation& liquidation) { liquidations.push_back(liquidation); },
                .on_refused = [this](const std::string_view topic) { refused.emplace_back(topic); },
                .on_instrument_error = [this](const InstrumentLoadError& error) { load_errors.push_back(error); },
                .on_disconnected = [this](const FeedOutage& outage) { disconnected.emplace_back(outage); },
                .on_reconnected = [this](const FeedOutage& outage) { reconnected.emplace_back(outage); },
            });
            return *feed;
        }

        static inline scoof::test::Certificate certificate;
        scoof::test::WsTestServer server{certificate};
        scoof::io::IOContext context;
        scoof::Instruments instruments;
        scoof::Currencies currencies;
        int fetches = 0;
        bool failing = false;
        bool holding = false;
        std::vector<FetchHandler> held;
        std::vector<QuoteTick> quotes;
        std::vector<TradeTick> trades;
        std::vector<Bar> bars;
        std::vector<OrderBookDeltas> books;
        std::vector<FundingRate> funding_rates;
        std::vector<Liquidation> liquidations;
        std::vector<std::string> refused;
        std::vector<InstrumentLoadError> load_errors;
        std::vector<RecordedOutage> disconnected;
        std::vector<RecordedOutage> reconnected;
        unsigned book_depth = 50;
        std::optional<MarketFeed> feed; // last, so it goes first
    };
}

TEST_F(MarketFeedTest, TurnsBybitsPushesIntoTheModelsData) {
    auto& market = make();
    ASSERT_TRUE(market.subscribe_quotes("BTCUSDT-LINEAR.BYBIT"));
    ASSERT_TRUE(market.subscribe_trades("BTCUSDT-LINEAR.BYBIT"));
    ASSERT_TRUE(market.subscribe_bars("BTCUSDT-LINEAR.BYBIT-1-MINUTE-LAST-EXTERNAL"));
    market.start();

    ASSERT_TRUE(run_until(context, [&] { return !server.received_on(0).empty(); }));
    EXPECT_TRUE(market.ready());
    EXPECT_EQ(server.received_on(0).front(), R"({"req_id":"1","op":"subscribe","args":["kline.1.BTCUSDT","orderbook.1.BTCUSDT","publicTrade.BTCUSDT"]})");

    server.send(std::string(BOOK));
    server.send(std::string(TRADE));
    server.send(std::string(KLINE));
    ASSERT_TRUE(run_until(context, [&] { return !quotes.empty() && !trades.empty() && !bars.empty(); }));

    const auto& quote = quotes.front();
    EXPECT_EQ(quote.instrument_id().value(), "BTCUSDT-LINEAR.BYBIT");
    EXPECT_EQ(quote.bid(), Price(1649350, 2));
    EXPECT_EQ(quote.ask(), Price(1661100, 2));
    EXPECT_EQ(quote.bid_size(), Quantity(6, 3));
    EXPECT_EQ(quote.ts_venue(), 1672304484976ms); // the matching engine's time
    EXPECT_EQ(quote.ts_local(), NOW);

    EXPECT_EQ(trades.front().aggressor(), scoof::AggressorSide::Seller);
    EXPECT_EQ(trades.front().price(), Price(1657850, 2));

    EXPECT_EQ(bars.front().bar_type().to_string(), "BTCUSDT-LINEAR.BYBIT-1-MINUTE-LAST-EXTERNAL");
    EXPECT_EQ(bars.front().close(), Price(1667700, 2));

    const auto& stats = market.stats();
    EXPECT_EQ(stats.quotes, 1u);
    EXPECT_EQ(stats.trades, 1u);
    EXPECT_EQ(stats.bars, 1u);
    EXPECT_EQ(stats.unconvertible, 0u);
}

TEST_F(MarketFeedTest, BarTypesOfOneKlineEachGetTheirBar) {
    auto& market = make();
    ASSERT_TRUE(market.subscribe_bars("BTCUSDT-LINEAR.BYBIT-1-MINUTE-LAST-EXTERNAL"));
    ASSERT_TRUE(market.subscribe_bars("BTCUSDT-LINEAR.BYBIT-60-SECOND-LAST-EXTERNAL")); // the same kline
    market.start();
    ASSERT_TRUE(run_until(context, [&] { return !server.received_on(0).empty(); }));
    EXPECT_EQ(server.received_on(0).front(), R"({"req_id":"1","op":"subscribe","args":["kline.1.BTCUSDT"]})");

    server.send(std::string(KLINE));
    ASSERT_TRUE(run_until(context, [&] { return bars.size() == 2; }));
    EXPECT_NE(bars[0].bar_type().to_string(), bars[1].bar_type().to_string());
}

TEST_F(MarketFeedTest, RejectsKeysItCannotServe) {
    auto& market = make();
    EXPECT_FALSE(market.subscribe_quotes("BTCUSDT-LINEAR.OKX"));
    EXPECT_FALSE(market.subscribe_quotes("BTCUSDT.BYBIT"));
    EXPECT_FALSE(market.subscribe_trades("BTC-29DEC23-80000-C-OPTION.BYBIT")); // options are not modelled
    EXPECT_FALSE(market.subscribe_bars("BTCUSDT-LINEAR.BYBIT-1-MINUTE-BID-EXTERNAL"));
    EXPECT_FALSE(market.subscribe_bars("BTCUSDT-LINEAR.BYBIT-1-MINUTE-LAST-INTERNAL"));
    EXPECT_FALSE(market.subscribe_bars("BTCUSDT-LINEAR.BYBIT-2-MINUTE-LAST-EXTERNAL"));
    EXPECT_FALSE(market.subscribe_bars("not a bar type"));
    EXPECT_FALSE(market.unsubscribe_bars("BTCUSDT-LINEAR.BYBIT-1-MINUTE-LAST-EXTERNAL")); // never subscribed
}

TEST_F(MarketFeedTest, StreamsWaitForTheInstrumentsWhichAreRetried) {
    failing = true;
    auto& market = make();
    ASSERT_TRUE(market.subscribe_quotes("BTCUSDT-LINEAR.BYBIT"));
    market.start();
    ASSERT_TRUE(run_until(context, [&] { return load_errors.size() == 2; }));
    EXPECT_FALSE(market.ready());
    EXPECT_EQ(server.connections(), 0u);
    EXPECT_EQ(load_errors.front().detail, "HTTP 500: down");

    failing = false;
    ASSERT_TRUE(run_until(context, [&] { return market.ready() && !server.received_on(0).empty(); }));
    EXPECT_EQ(fetches, 3);
}

TEST_F(MarketFeedTest, CountsWhatItCannotUse) {
    auto& market = make();
    ASSERT_TRUE(market.subscribe_quotes("ETHUSDT-LINEAR.BYBIT")); // not among the instruments loaded
    market.start();
    ASSERT_TRUE(run_until(context, [&] { return !server.received_on(0).empty(); }));

    std::string eth(BOOK);
    eth.replace(eth.find("orderbook.1.BTCUSDT"), 19, "orderbook.1.ETHUSDT");
    eth.replace(eth.find("\"s\":\"BTCUSDT\""), 13, "\"s\":\"ETHUSDT\"");
    server.send(eth);
    server.send("not json");
    server.send(R"({"success":false,"ret_msg":"error:handler not found","conn_id":"x","req_id":"","op":"subscribe"})");
    ASSERT_TRUE(run_until(context, [&] { return market.stats().messages == 3; }));
    EXPECT_EQ(market.stats().unconvertible, 1u);
    EXPECT_EQ(market.stats().unreadable, 1u);
    EXPECT_EQ(market.stats().rejected, 1u);
    EXPECT_TRUE(quotes.empty());
}

TEST_F(MarketFeedTest, UnsubscribeAndReconnect) {
    auto& market = make();
    ASSERT_TRUE(market.subscribe_quotes("BTCUSDT-LINEAR.BYBIT"));
    ASSERT_TRUE(market.subscribe_trades("BTCUSDT-LINEAR.BYBIT"));
    market.start();
    ASSERT_TRUE(run_until(context, [&] { return !server.received_on(0).empty(); }));

    ASSERT_TRUE(market.unsubscribe_trades("BTCUSDT-LINEAR.BYBIT"));
    ASSERT_TRUE(run_until(context, [&] { return server.received_on(0).size() == 2; }));
    EXPECT_EQ(server.received_on(0).back(), R"({"op":"unsubscribe","args":["publicTrade.BTCUSDT"]})");

    server.drop();
    ASSERT_TRUE(run_until(context, [&] { return !server.received_on(1).empty(); }));
    EXPECT_EQ(server.received_on(1).front(), R"({"req_id":"2","op":"subscribe","args":["orderbook.1.BTCUSDT"]})");
    EXPECT_EQ(market.stats().disconnects, 1u);
}

// A delta of the depth-1 book: a new best bid, the ask as it was.
constexpr std::string_view BID_DELTA = R"({"topic":"orderbook.1.BTCUSDT","type":"delta","ts":1672304485000,
    "data":{"s":"BTCUSDT","b":[["16500.0","0.010"]],"a":[],"u":18521289,"seq":7961638725},"cts":1672304484999})";

TEST_F(MarketFeedTest, TheBookOutlivesUnsubscribesThatDoNotEndItsQuotes) {
    auto& market = make();
    ASSERT_TRUE(market.subscribe_quotes("BTCUSDT-LINEAR.BYBIT"));
    ASSERT_TRUE(market.subscribe_quotes("BTCUSDT-LINEAR.BYBIT")); // a second subscriber
    ASSERT_TRUE(market.subscribe_trades("BTCUSDT-LINEAR.BYBIT"));
    market.start();
    ASSERT_TRUE(run_until(context, [&] { return !server.received_on(0).empty(); }));
    server.send(std::string(BOOK));
    ASSERT_TRUE(run_until(context, [&] { return quotes.size() == 1; }));

    // Neither the trades going, nor one of two quote subscribers, takes the book with them.
    ASSERT_TRUE(market.unsubscribe_trades("BTCUSDT-LINEAR.BYBIT"));
    ASSERT_TRUE(market.unsubscribe_quotes("BTCUSDT-LINEAR.BYBIT"));
    ASSERT_TRUE(run_until(context, [&] { return server.received_on(0).size() == 2; }));
    server.send(std::string(BID_DELTA));
    ASSERT_TRUE(run_until(context, [&] { return quotes.size() == 2; }));
    EXPECT_EQ(quotes.back().bid(), Price(1650000, 2));
    EXPECT_EQ(quotes.back().ask(), Price(1661100, 2)); // from the snapshot
}

TEST_F(MarketFeedTest, UnsubscribingWhatWasNeverSubscribedConnectsNothing) {
    auto& market = make();
    market.start();
    ASSERT_TRUE(run_until(context, [&] { return market.ready(); }));
    ASSERT_TRUE(market.unsubscribe_quotes("BTCUSDT-LINEAR.BYBIT"));
    ASSERT_TRUE(market.unsubscribe_trades("BTCUSDT-SPOT.BYBIT"));
    run_for(context, 100ms);
    EXPECT_EQ(server.connections(), 0u);
}

TEST_F(MarketFeedTest, ALoadEndingAfterStopIsKept) {
    holding = true;
    auto& market = make();
    ASSERT_TRUE(market.subscribe_quotes("BTCUSDT-LINEAR.BYBIT"));
    market.start();
    market.stop();
    release(); // the load ends now, after the stop
    EXPECT_TRUE(market.ready());
    EXPECT_EQ(server.connections(), 0u) << "stopped: no stream";

    market.start(); // the instruments are there: straight to the streams
    ASSERT_TRUE(run_until(context, [&] { return !server.received_on(0).empty(); }));
    EXPECT_EQ(fetches, 1);
}

// The depth-50 book: a snapshot, then a delta deleting a bid and adding an ask.
constexpr std::string_view DEPTH_SNAPSHOT = R"({"topic":"orderbook.50.BTCUSDT","type":"snapshot","ts":1672304484978,
    "data":{"s":"BTCUSDT","b":[["16493.5","0.006"],["16493.0","0.100"]],"a":[["16611.0","0.029"]],"u":100,"seq":7961638724},"cts":1672304484976})";

std::string depth_delta(const unsigned update_id) {
    return std::format(R"({{"topic":"orderbook.50.BTCUSDT","type":"delta","ts":1672304485000,
        "data":{{"s":"BTCUSDT","b":[["16493.0","0"]],"a":[["16612.0","0.500"]],"u":{},"seq":7961638725}},"cts":1672304484999}})", update_id);
}

TEST_F(MarketFeedTest, KeepsOrderBooksFromASnapshotAndItsDeltas) {
    auto& market = make();
    ASSERT_TRUE(market.subscribe_book("BTCUSDT-LINEAR.BYBIT"));
    market.start();
    ASSERT_TRUE(run_until(context, [&] { return !server.received_on(0).empty(); }));
    EXPECT_EQ(server.received_on(0).front(), R"({"req_id":"1","op":"subscribe","args":["orderbook.50.BTCUSDT"]})");

    server.send(std::string(DEPTH_SNAPSHOT));
    server.send(depth_delta(101));
    ASSERT_TRUE(run_until(context, [&] { return books.size() == 2; }));
    EXPECT_TRUE(books[0].is_snapshot());
    EXPECT_EQ(books[0].sequence(), 100u);
    EXPECT_EQ(books[0].ts_venue(), 1672304484976ms); // the matching engine's time
    EXPECT_EQ(books[0].ts_local(), NOW);
    EXPECT_FALSE(books[1].is_snapshot());
    EXPECT_EQ(books[1].sequence(), 101u);

    scoof::OrderBook book(*scoof::InstrumentId::from("BTCUSDT-LINEAR.BYBIT"), 2, 3);
    ASSERT_TRUE(book.apply(books[0]));
    ASSERT_TRUE(book.apply(books[1]));
    EXPECT_EQ(book.levels(BookSide::Bid), 1u);
    EXPECT_EQ(book.best_bid()->price, Price(1649350, 2));
    EXPECT_EQ(book.levels(BookSide::Ask), 2u);
    EXPECT_EQ(book.size_at(BookSide::Ask, Price(1661200, 2)), Quantity(500, 3));
    EXPECT_EQ(market.stats().books, 2u);
}

TEST_F(MarketFeedTest, ABookOutOfSyncIsSubscribedToAgainForASnapshot) {
    auto& market = make();
    ASSERT_TRUE(market.subscribe_book("BTCUSDT-LINEAR.BYBIT"));
    market.start();
    ASSERT_TRUE(run_until(context, [&] { return !server.received_on(0).empty(); }));
    server.send(std::string(DEPTH_SNAPSHOT));
    server.send(depth_delta(101));
    server.send(depth_delta(101)); // out of order: one went missing, or came twice
    ASSERT_TRUE(run_until(context, [&] { return server.received_on(0).size() == 3; }));
    EXPECT_EQ(server.received_on(0)[1], R"({"op":"unsubscribe","args":["orderbook.50.BTCUSDT"]})");
    EXPECT_EQ(server.received_on(0)[2], R"({"req_id":"2","op":"subscribe","args":["orderbook.50.BTCUSDT"]})");
    EXPECT_EQ(market.stats().book_resyncs, 1u);

    // Until the snapshot, deltas are dropped, and ask for nothing more.
    server.send(depth_delta(102));
    server.send(std::string(DEPTH_SNAPSHOT));
    ASSERT_TRUE(run_until(context, [&] { return books.size() == 3; }));
    EXPECT_TRUE(books.back().is_snapshot());
    EXPECT_EQ(market.stats().book_resyncs, 1u);
    EXPECT_EQ(server.received_on(0).size(), 3u);
}

TEST_F(MarketFeedTest, ABookMissingAnUpdateItCouldNotTakeIsSubscribedToAgain) {
    auto& market = make();
    ASSERT_TRUE(market.subscribe_book("BTCUSDT-LINEAR.BYBIT"));
    market.start();
    ASSERT_TRUE(run_until(context, [&] { return !server.received_on(0).empty(); }));
    server.send(std::string(DEPTH_SNAPSHOT));
    // A price finer than the prices' precision, which the book cannot take: it is a change short.
    server.send(R"({"topic":"orderbook.50.BTCUSDT","type":"delta","ts":1672304485000,
        "data":{"s":"BTCUSDT","b":[],"a":[["16612.005","0.500"]],"u":101,"seq":7961638725},"cts":1672304484999})");
    ASSERT_TRUE(run_until(context, [&] { return server.received_on(0).size() == 3; }));
    EXPECT_EQ(server.received_on(0)[1], R"({"op":"unsubscribe","args":["orderbook.50.BTCUSDT"]})");
    EXPECT_EQ(server.received_on(0)[2], R"({"req_id":"2","op":"subscribe","args":["orderbook.50.BTCUSDT"]})");
    EXPECT_EQ(market.stats().book_resyncs, 1u);
    EXPECT_EQ(market.stats().unconvertible, 1u);

    server.send(std::string(DEPTH_SNAPSHOT));
    ASSERT_TRUE(run_until(context, [&] { return books.size() == 2; }));
    EXPECT_TRUE(books.back().is_snapshot());
}

TEST_F(MarketFeedTest, QuotesSubscribedToAgainStartFromTheirFirstPush) {
    auto& market = make();
    ASSERT_TRUE(market.subscribe_quotes("BTCUSDT-LINEAR.BYBIT"));
    market.start();
    ASSERT_TRUE(run_until(context, [&] { return !server.received_on(0).empty(); }));
    server.send(std::string(BOOK));
    ASSERT_TRUE(run_until(context, [&] { return quotes.size() == 1; }));

    ASSERT_TRUE(market.unsubscribe_quotes("BTCUSDT-LINEAR.BYBIT"));
    ASSERT_TRUE(run_until(context, [&] { return server.received_on(0).size() == 2; }));
    server.send(std::string(BOOK)); // pushed before Bybit took the unsubscribe: of no book kept
    run_for(context, 50ms);

    // The same top of the book as before is news to the new subscription.
    ASSERT_TRUE(market.subscribe_quotes("BTCUSDT-LINEAR.BYBIT"));
    ASSERT_TRUE(run_until(context, [&] { return server.received_on(0).size() == 3; }));
    const auto before = quotes.size();
    server.send(std::string(BOOK));
    ASSERT_TRUE(run_until(context, [&] { return quotes.size() == before + 1; }));
}

TEST_F(MarketFeedTest, ReconnectingStartsBooksOver) {
    auto& market = make();
    ASSERT_TRUE(market.subscribe_book("BTCUSDT-LINEAR.BYBIT"));
    market.start();
    ASSERT_TRUE(run_until(context, [&] { return !server.received_on(0).empty(); }));
    server.send(std::string(DEPTH_SNAPSHOT));
    ASSERT_TRUE(run_until(context, [&] { return books.size() == 1; }));

    server.drop();
    ASSERT_TRUE(run_until(context, [&] { return server.connections() == 2 && !server.received_on(1).empty(); }));
    server.send(depth_delta(101)); // not of the new connection's book: dropped
    server.send(std::string(DEPTH_SNAPSHOT));
    ASSERT_TRUE(run_until(context, [&] { return books.size() == 2; }));
    EXPECT_TRUE(books.back().is_snapshot());
    EXPECT_EQ(market.stats().book_resyncs, 0u);
}

TEST_F(MarketFeedTest, BooksOnlyOfDepthsBybitServes) {
    EXPECT_FALSE(make().subscribe_book("BTC-29DEC23-80000-C-OPTION.BYBIT")); // options are not modelled
    EXPECT_TRUE(make().subscribe_book("BTCUSDT-SPOT.BYBIT"));
    book_depth = 1; // the quotes' book
    EXPECT_FALSE(make().subscribe_book("BTCUSDT-LINEAR.BYBIT"));
}

// Bybit refuses a whole request for one topic it has not, naming it; spot says it otherwise.
std::string refusal(const std::string_view request_id, const std::string_view topic) {
    return std::format(R"({{"success":false,"ret_msg":"error:handler not found,topic:{}","conn_id":"x","req_id":"{}","op":"subscribe"}})", topic, request_id);
}

TEST_F(MarketFeedTest, ATopicBybitHasNotIsDroppedAndTheRestServed) {
    auto& market = make();
    ASSERT_TRUE(market.subscribe_quotes("BTCUSDT-LINEAR.BYBIT"));
    ASSERT_TRUE(market.subscribe_quotes("NOSUCHUSDT-LINEAR.BYBIT")); // an id Bybit has no instrument of
    market.start();
    ASSERT_TRUE(run_until(context, [&] { return !server.received_on(0).empty(); }));
    EXPECT_EQ(server.received_on(0).front(), R"({"req_id":"1","op":"subscribe","args":["orderbook.1.BTCUSDT","orderbook.1.NOSUCHUSDT"]})");

    // Each topic of the refused request asked for alone, then the one at fault dropped.
    server.send(refusal("1", "orderbook.1.NOSUCHUSDT"));
    ASSERT_TRUE(run_until(context, [&] { return server.received_on(0).size() == 3; }));
    EXPECT_EQ(server.received_on(0)[1], R"({"req_id":"2","op":"subscribe","args":["orderbook.1.BTCUSDT"]})");
    EXPECT_EQ(server.received_on(0)[2], R"({"req_id":"3","op":"subscribe","args":["orderbook.1.NOSUCHUSDT"]})");
    server.send(R"({"success":false,"ret_msg":"Invalid symbol :[orderbook.1.NOSUCHUSDT]","conn_id":"x","req_id":"3","op":"subscribe"})");
    server.send(std::string(BOOK));
    ASSERT_TRUE(run_until(context, [&] { return !quotes.empty(); }));
    EXPECT_EQ(refused, (std::vector<std::string>{"orderbook.1.NOSUCHUSDT"}));
    EXPECT_EQ(market.stats().refused_topics, 1u);
    EXPECT_EQ(market.stats().rejected, 2u);

    // Not asked for again on reconnecting.
    server.drop();
    ASSERT_TRUE(run_until(context, [&] { return !server.received_on(1).empty(); }));
    EXPECT_EQ(server.received_on(1).front(), R"({"req_id":"4","op":"subscribe","args":["orderbook.1.BTCUSDT"]})");
}

TEST_F(MarketFeedTest, OtherRefusalsDropNothing) {
    auto& market = make();
    ASSERT_TRUE(market.subscribe_quotes("BTCUSDT-LINEAR.BYBIT"));
    market.start();
    ASSERT_TRUE(run_until(context, [&] { return !server.received_on(0).empty(); }));
    server.send(R"({"success":false,"ret_msg":"error:too many requests","conn_id":"x","req_id":"1","op":"subscribe"})");
    ASSERT_TRUE(run_until(context, [&] { return market.stats().rejected == 1; }));
    run_for(context, 50ms);
    EXPECT_EQ(server.received_on(0).size(), 1u);
    EXPECT_EQ(market.stats().refused_topics, 0u);
}

// BTCUSDT's ticker, as Bybit pushes it: a snapshot, then deltas of what changed.
constexpr std::string_view TICKER = R"({"topic":"tickers.BTCUSDT","type":"snapshot",
    "data":{"symbol":"BTCUSDT","tickDirection":"PlusTick","lastPrice":"17216.00","markPrice":"17217.33","indexPrice":"17227.36",
            "nextFundingTime":"1673280000000","fundingRate":"-0.000212","bid1Price":"17215.50","bid1Size":"84.489",
            "ask1Price":"17216.00","ask1Size":"83.020"},
    "cs":24987956059,"ts":1673272861686})";

constexpr std::string_view MARK_DELTA = R"({"topic":"tickers.BTCUSDT","type":"delta",
    "data":{"symbol":"BTCUSDT","markPrice":"17218.00"},"cs":24987956060,"ts":1673272861786})";

constexpr std::string_view RATE_DELTA = R"({"topic":"tickers.BTCUSDT","type":"delta",
    "data":{"symbol":"BTCUSDT","markPrice":"17219.10","fundingRate":"-0.0002"},"cs":24987956061,"ts":1673272861886})";

// Once the rate is charged: the next funding time, eight hours on, with the next forecast.
constexpr std::string_view NEXT_PERIOD = R"({"topic":"tickers.BTCUSDT","type":"delta",
    "data":{"symbol":"BTCUSDT","nextFundingTime":"1673308800000","fundingRate":"0.0001"},"cs":24987956062,"ts":1673280000500})";

TEST_F(MarketFeedTest, FundingRatesComeFromTheTickerWhenTheyChange) {
    auto& market = make();
    ASSERT_TRUE(market.subscribe_funding("BTCUSDT-LINEAR.BYBIT"));
    market.start();
    ASSERT_TRUE(run_until(context, [&] { return !server.received_on(0).empty(); }));
    EXPECT_EQ(server.received_on(0).front(), R"({"req_id":"1","op":"subscribe","args":["tickers.BTCUSDT"]})");

    server.send(std::string(TICKER));
    ASSERT_TRUE(run_until(context, [&] { return !funding_rates.empty(); }));
    const auto& first = funding_rates.front();
    EXPECT_EQ(first.instrument_id().value(), "BTCUSDT-LINEAR.BYBIT");
    EXPECT_EQ(first.rate(), scoof::Rate(-212, 6));
    EXPECT_EQ(first.funding_time(), 1673280000000ms);
    EXPECT_EQ(first.mark_price(), Price(1721733, 2));
    EXPECT_EQ(first.ts_venue(), 1673272861686ms);
    EXPECT_EQ(first.ts_local(), NOW);
    EXPECT_FALSE(first.is_settled()); // Bybit's forecast

    // The mark price alone moved: nothing new. Then the rate did, then the period.
    server.send(std::string(MARK_DELTA));
    server.send(std::string(RATE_DELTA));
    server.send(std::string(NEXT_PERIOD));
    ASSERT_TRUE(run_until(context, [&] { return funding_rates.size() == 3; }));
    EXPECT_EQ(funding_rates[1].rate(), scoof::Rate(-2, 4));
    EXPECT_EQ(funding_rates[1].funding_time(), 1673280000000ms);
    EXPECT_EQ(funding_rates[1].mark_price(), Price(1721910, 2)); // the delta's, merged
    EXPECT_EQ(funding_rates[2].rate(), scoof::Rate(1, 4));
    EXPECT_EQ(funding_rates[2].funding_time(), 1673308800000ms);
    EXPECT_EQ(funding_rates[2].mark_price(), Price(1721910, 2)); // as last pushed
    EXPECT_EQ(market.stats().funding_rates, 3u);
    run_for(context, 50ms);
    EXPECT_EQ(funding_rates.size(), 3u);
}

TEST_F(MarketFeedTest, AReconnectionPassesTheRateOnAgain) {
    auto& market = make();
    ASSERT_TRUE(market.subscribe_funding("BTCUSDT-LINEAR.BYBIT"));
    market.start();
    ASSERT_TRUE(run_until(context, [&] { return !server.received_on(0).empty(); }));
    server.send(std::string(TICKER));
    ASSERT_TRUE(run_until(context, [&] { return funding_rates.size() == 1; }));

    server.drop();
    ASSERT_TRUE(run_until(context, [&] { return !server.received_on(1).empty(); }));
    server.send(std::string(TICKER));
    ASSERT_TRUE(run_until(context, [&] { return funding_rates.size() == 2; }));
    EXPECT_EQ(funding_rates[1].rate(), funding_rates[0].rate());
}

TEST_F(MarketFeedTest, SpotHasNoFunding) {
    auto& market = make();
    EXPECT_FALSE(market.subscribe_funding("BTCUSDT-SPOT.BYBIT"));
    EXPECT_FALSE(market.subscribe_funding("BTC-29DEC23-80000-C-OPTION.BYBIT"));
    EXPECT_FALSE(market.unsubscribe_funding("BTCUSDT-SPOT.BYBIT"));
}

TEST_F(MarketFeedTest, LiquidationsArePassedOnAsBybitPushesThem) {
    auto& market = make();
    ASSERT_TRUE(market.subscribe_liquidations("BTCUSDT-LINEAR.BYBIT"));
    market.start();
    ASSERT_TRUE(run_until(context, [&] { return !server.received_on(0).empty(); }));
    EXPECT_EQ(server.received_on(0).front(), R"({"req_id":"1","op":"subscribe","args":["allLiquidation.BTCUSDT"]})");

    server.send(std::string(LIQUIDATIONS));
    ASSERT_TRUE(run_until(context, [&] { return market.stats().messages == 1; }));
    ASSERT_EQ(liquidations.size(), 1u);
    const auto& first = liquidations.front();
    EXPECT_EQ(first.instrument_id().value(), "BTCUSDT-LINEAR.BYBIT");
    EXPECT_EQ(first.side(), PositionSide::Long); // Bybit's Buy
    EXPECT_EQ(first.price(), Price(10123450, 2));
    EXPECT_EQ(first.size(), Quantity(25, 3));
    EXPECT_EQ(first.ts_venue(), 1794063706448ms);
    EXPECT_EQ(first.ts_local(), NOW);
    EXPECT_EQ(market.stats().liquidations, 1u);
    EXPECT_EQ(market.stats().unconvertible, 1u); // the short's price is finer than the tick

    ASSERT_TRUE(market.unsubscribe_liquidations("BTCUSDT-LINEAR.BYBIT"));
    ASSERT_TRUE(run_until(context, [&] { return server.received_on(0).size() == 2; }));
    EXPECT_EQ(server.received_on(0)[1], R"({"op":"unsubscribe","args":["allLiquidation.BTCUSDT"]})");
}

TEST_F(MarketFeedTest, SpotHasNoLiquidations) {
    auto& market = make();
    EXPECT_FALSE(market.subscribe_liquidations("BTCUSDT-SPOT.BYBIT"));
    EXPECT_FALSE(market.subscribe_liquidations("BTC-29DEC23-80000-C-OPTION.BYBIT"));
    EXPECT_FALSE(market.unsubscribe_liquidations("BTCUSDT-SPOT.BYBIT"));
}

TEST_F(MarketFeedTest, ALostConnectionIsToldWithWhatItCarriedAndAgainOnceItIsBack) {
    auto& market = make();
    ASSERT_TRUE(market.subscribe_trades("BTCUSDT-LINEAR.BYBIT"));
    ASSERT_TRUE(market.subscribe_quotes("BTCUSDT-LINEAR.BYBIT"));
    ASSERT_TRUE(market.subscribe_book("BTCUSDT-LINEAR.BYBIT"));
    ASSERT_TRUE(market.subscribe_funding("BTCUSDT-LINEAR.BYBIT"));
    ASSERT_TRUE(market.subscribe_bars("BTCUSDT-LINEAR.BYBIT-1-MINUTE-LAST-EXTERNAL"));
    ASSERT_TRUE(market.subscribe_bars("BTCUSDT-LINEAR.BYBIT-60-SECOND-LAST-EXTERNAL")); // the same kline
    market.start();
    ASSERT_TRUE(run_until(context, [&] { return !server.received_on(0).empty(); }));
    EXPECT_TRUE(disconnected.empty()); // the first connection ends no outage
    EXPECT_TRUE(reconnected.empty());

    // What is no longer subscribed to was not lost.
    ASSERT_TRUE(market.unsubscribe_funding("BTCUSDT-LINEAR.BYBIT"));
    ASSERT_TRUE(run_until(context, [&] { return server.received_on(0).size() == 2; }));

    server.drop();
    ASSERT_TRUE(run_until(context, [&] { return !reconnected.empty(); }));
    const std::vector<FeedSubscription> lost{
        {.data = FeedData::Quotes, .key = "BTCUSDT-LINEAR.BYBIT"},
        {.data = FeedData::Trades, .key = "BTCUSDT-LINEAR.BYBIT"},
        {.data = FeedData::Bars, .key = "BTCUSDT-LINEAR.BYBIT-1-MINUTE-LAST-EXTERNAL"},
        {.data = FeedData::Bars, .key = "BTCUSDT-LINEAR.BYBIT-60-SECOND-LAST-EXTERNAL"},
        {.data = FeedData::Book, .key = "BTCUSDT-LINEAR.BYBIT"},
    };
    ASSERT_EQ(disconnected.size(), 1u);
    EXPECT_EQ(disconnected[0].stream, "linear");
    EXPECT_EQ(disconnected[0].since, NOW);
    EXPECT_FALSE(disconnected[0].until);
    EXPECT_EQ(disconnected[0].subscriptions, lost);
    ASSERT_EQ(reconnected.size(), 1u);
    EXPECT_EQ(reconnected[0].stream, "linear");
    EXPECT_EQ(reconnected[0].since, NOW);
    EXPECT_EQ(reconnected[0].until, NOW);
    EXPECT_EQ(reconnected[0].subscriptions, lost);
}

TEST_F(MarketFeedTest, AStopIsNoOutage) {
    auto& market = make();
    ASSERT_TRUE(market.subscribe_trades("BTCUSDT-LINEAR.BYBIT"));
    market.start();
    ASSERT_TRUE(run_until(context, [&] { return !server.received_on(0).empty(); }));

    market.stop();
    market.start();
    ASSERT_TRUE(run_until(context, [&] { return server.connections() == 2 && !server.received_on(1).empty(); }));
    run_for(context, 50ms);
    EXPECT_TRUE(disconnected.empty());
    EXPECT_TRUE(reconnected.empty());
}
