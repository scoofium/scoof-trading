#include <gtest/gtest.h>

#include <chrono>
#include <format>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "WsTestServer.h"
#include "adapter/binance/feed/MarketFeed.h"
#include "adapter/binance/protocol/Endpoints.h"
#include "model/book/OrderBook.h"
#include "support/adapter_test_utils.h"
#include "support/binance_test_data.h"

namespace {
    namespace api = scoof::binance;
    using scoof::Bar;
    using scoof::BookSide;
    using scoof::FundingRate;
    using scoof::Liquidation;
    using scoof::OrderBookDeltas;
    using scoof::PositionSide;
    using scoof::Price;
    using scoof::Quantity;
    using scoof::QuoteTick;
    using scoof::Rate;
    using scoof::TradeTick;
    using scoof::adapter::FetchHandler;
    using scoof::adapter::binance::InstrumentLoadError;
    using scoof::adapter::binance::MarketFeed;
    using scoof::adapter::binance::MarketFeedConfig;
    using scoof::adapter::binance::MarketRoute;
    using scoof::adapter::test::BINANCE_EXCHANGE_INFO;
    using scoof::adapter::test::run_for;
    using scoof::adapter::test::run_until;
    using scoof::https::HttpsResponse;
    using scoof::https::HttpsResult;
    using namespace std::chrono_literals;

    constexpr auto NOW = 42ms; // the clock's every reading

    constexpr std::string_view BOOK_TICKER = R"({"e":"bookTicker","u":400900217,"E":1796204246620,"T":1796204246618,
        "s":"BTCUSDT","b":"86000.10","B":"1.500","a":"86000.20","A":"0.250"})";

    constexpr std::string_view AGG_TRADE = R"({"e":"aggTrade","E":1796204246620,"s":"BTCUSDT","a":3562474692,
        "p":"86000.10","q":"0.010","nq":"0.010","f":8370897045,"l":8370897047,"T":1796204246619,"m":true})";

    constexpr std::string_view KLINE = R"({"e":"kline","E":1796204280001,"s":"BTCUSDT","k":{"t":1796204220000,"T":1796204279999,
        "s":"BTCUSDT","i":"1m","f":100,"L":200,"o":"86000.00","c":"86010.50","h":"86020.00","l":"85990.00","v":"12.345","n":100,
        "x":true,"q":"1.0","V":"5.0","Q":"0.5","B":"0"}})";

    constexpr std::string_view FORCE_ORDER = R"({"e":"forceOrder","E":1796204246893,"o":{"s":"BTCUSDT","S":"SELL","o":"LIMIT",
        "f":"IOC","q":"0.014","p":"85500.10","ap":"85600.00","X":"FILLED","l":"0.014","z":"0.014","T":1796204246890}})";

    std::string mark_price(const std::string_view rate, const std::string_view mark = "86000.12345") {
        return std::format(R"({{"e":"markPriceUpdate","E":1796204247000,"s":"BTCUSDT","p":"{}","i":"86001.0","P":"86002.0",
            "r":"{}","T":1796208000000}})", mark, rate);
    }

    // A change of the book of BTCUSDT numbered `first` to `last`, after `previous`: a bid of
    // 85999.90 gone, an ask of 86000.30 of `ask_size`.
    std::string depth(const unsigned first, const unsigned last, const unsigned previous, const std::string_view ask_size = "0.500") {
        return std::format(R"({{"e":"depthUpdate","E":1796204246700,"T":1796204246699,"s":"BTCUSDT","U":{},"u":{},"pu":{},
            "b":[["85999.90","0"]],"a":[["86000.30","{}"]]}})", first, last, previous, ask_size);
    }

    // The book of BTCUSDT as of update `last_update_id`.
    std::string snapshot(const unsigned last_update_id) {
        return std::format(R"({{"lastUpdateId":{},"E":1796204246650,"T":1796204246648,
            "bids":[["86000.10","1.500"],["85999.90","2.000"]],"asks":[["86000.20","0.250"]]}})", last_update_id);
    }

    class BinanceMarketFeedTest: public testing::Test {
    protected:
        static void SetUpTestSuite() {
            certificate = scoof::test::make_localhost_certificate();
        }

        MarketFeedConfig config() {
            MarketFeedConfig out;
            out.endpoint = [this](const MarketRoute route) {
                const auto& server = route == MarketRoute::Public ? public_server : market_server;
                return scoof::ws::WSEndpoint{.host = "localhost", .port = server.port(), .target = "/ws"};
            };
            out.stream.ws.ca_certificates = certificate.cert_pem;
            out.stream.backoff = {.initial = 20ms, .jitter = 0.0};
            out.instrument_retry = {.initial = 20ms, .jitter = 0.0};
            out.snapshot_retry = 20ms;
            out.book_depth = book_depth;
            out.clock = [] { return NOW; };
            return out;
        }

        // Answers exchangeInfo at once; keeps the snapshots' handlers for the test to answer.
        scoof::adapter::RestFetch fetch() {
            return [this](std::string target, FetchHandler handler) {
                if (target == api::EXCHANGE_INFO_TARGET) {
                    handler(HttpsResponse{.status = 200, .body = std::string(BINANCE_EXCHANGE_INFO)});
                    return;
                }
                snapshot_targets.push_back(std::move(target));
                snapshot_handlers.push_back(std::move(handler));
            };
        }

        // Answers the snapshot asked for last with `body`.
        void answer_snapshot(std::string body, const unsigned status = 200) {
            ASSERT_FALSE(snapshot_handlers.empty());
            auto handler = std::move(snapshot_handlers.back());
            snapshot_handlers.pop_back();
            handler(HttpsResult(HttpsResponse{.status = status, .body = std::move(body)}));
        }

        MarketFeed& make() {
            feed.emplace(context, fetch(), instruments, currencies, config(), scoof::adapter::binance::MarketFeedCallbacks{
                .on_quote = [this](const QuoteTick& quote) { quotes.push_back(quote); },
                .on_trade = [this](const TradeTick& trade) { trades.push_back(trade); },
                .on_bar = [this](const Bar& bar) { bars.push_back(bar); },
                .on_book = [this](const OrderBookDeltas& deltas) { books.push_back(deltas); },
                .on_funding = [this](const FundingRate& funding) { funding_rates.push_back(funding); },
                .on_liquidation = [this](const Liquidation& liquidation) { liquidations.push_back(liquidation); },
                .on_instrument_error = [this](const InstrumentLoadError& error) { load_errors.push_back(error); },
            });
            return *feed;
        }

        // The book of BTCUSDT subscribed to, its first change received and its snapshot asked for.
        void subscribe_book() {
            auto& market = make();
            ASSERT_TRUE(market.subscribe_book("BTCUSDT-LINEAR.BINANCE"));
            market.start();
            ASSERT_TRUE(run_until(context, [&] { return !public_server.received_on(0).empty(); }));
            EXPECT_EQ(public_server.received_on(0).front(), R"({"method":"SUBSCRIBE","params":["btcusdt@depth@100ms"],"id":1})");
            EXPECT_TRUE(snapshot_handlers.empty()) << "not before a change has come";
            public_server.send(depth(98, 100, 97));
            ASSERT_TRUE(run_until(context, [&] { return !snapshot_handlers.empty(); }));
            EXPECT_EQ(snapshot_targets.back(), "/fapi/v1/depth?symbol=BTCUSDT&limit=1000");
        }

        static inline scoof::test::Certificate certificate;
        scoof::test::WsTestServer public_server{certificate};
        scoof::test::WsTestServer market_server{certificate};
        scoof::io::IOContext context;
        scoof::Instruments instruments;
        scoof::Currencies currencies;
        std::vector<std::string> snapshot_targets;
        std::vector<FetchHandler> snapshot_handlers;
        std::vector<QuoteTick> quotes;
        std::vector<TradeTick> trades;
        std::vector<Bar> bars;
        std::vector<OrderBookDeltas> books;
        std::vector<FundingRate> funding_rates;
        std::vector<Liquidation> liquidations;
        std::vector<InstrumentLoadError> load_errors;
        unsigned book_depth = 1000;
        std::optional<MarketFeed> feed; // last, so it goes first
    };
}

TEST_F(BinanceMarketFeedTest, TurnsBinancesPushesIntoTheModelsData) {
    auto& market = make();
    ASSERT_TRUE(market.subscribe_quotes("BTCUSDT-LINEAR.BINANCE"));
    ASSERT_TRUE(market.subscribe_trades("BTCUSDT-LINEAR.BINANCE"));
    ASSERT_TRUE(market.subscribe_bars("BTCUSDT-LINEAR.BINANCE-1-MINUTE-LAST-EXTERNAL"));
    ASSERT_TRUE(market.subscribe_liquidations("BTCUSDT-LINEAR.BINANCE"));
    market.start();

    // The books' route, and the rest's.
    ASSERT_TRUE(run_until(context, [&] { return !public_server.received_on(0).empty() && !market_server.received_on(0).empty(); }));
    EXPECT_TRUE(market.ready());
    EXPECT_EQ(public_server.received_on(0).front(), R"({"method":"SUBSCRIBE","params":["btcusdt@bookTicker"],"id":1})");
    EXPECT_EQ(market_server.received_on(0).front(), R"({"method":"SUBSCRIBE","params":["btcusdt@aggTrade","btcusdt@forceOrder","btcusdt@kline_1m"],"id":1})");
    // Answers to the requests, read and passed over.
    public_server.send(R"({"result":null,"id":1})");
    market_server.send(R"({"result":null,"id":1})");

    public_server.send(std::string(BOOK_TICKER));
    market_server.send(std::string(AGG_TRADE));
    market_server.send(std::string(KLINE));
    market_server.send(std::string(FORCE_ORDER));
    ASSERT_TRUE(run_until(context, [&] { return !quotes.empty() && !trades.empty() && !bars.empty() && !liquidations.empty(); }));

    const auto& quote = quotes.front();
    EXPECT_EQ(quote.instrument_id().value(), "BTCUSDT-LINEAR.BINANCE");
    EXPECT_EQ(quote.bid(), Price(8600010, 2));
    EXPECT_EQ(quote.ask(), Price(8600020, 2));
    EXPECT_EQ(quote.bid_size(), Quantity(1500, 3));
    EXPECT_EQ(quote.ts_venue(), 1796204246618ms); // the matching engine's time
    EXPECT_EQ(quote.ts_local(), NOW);

    const auto& trade = trades.front();
    EXPECT_EQ(trade.aggressor(), scoof::AggressorSide::Seller); // the buyer made it
    EXPECT_EQ(trade.size(), Quantity(10, 3));
    EXPECT_EQ(trade.trade_id(), "3562474692");
    EXPECT_EQ(trade.ts_venue(), 1796204246619ms);

    EXPECT_EQ(bars.front().bar_type().to_string(), "BTCUSDT-LINEAR.BINANCE-1-MINUTE-LAST-EXTERNAL");
    EXPECT_EQ(bars.front().close(), Price(8601050, 2));
    EXPECT_EQ(bars.front().volume(), Quantity(12345, 3));
    EXPECT_EQ(bars.front().ts_venue(), 1796204280000ms); // when it closed

    const auto& liquidation = liquidations.front();
    EXPECT_EQ(liquidation.side(), PositionSide::Long); // a sell closes a long
    EXPECT_EQ(liquidation.price(), Price(8550010, 2));
    EXPECT_EQ(liquidation.size(), Quantity(14, 3));

    const auto& stats = market.stats();
    EXPECT_EQ(stats.unconvertible, 0u);
    EXPECT_EQ(stats.unreadable, 0u);
    EXPECT_EQ(stats.rejected, 0u);
}

TEST_F(BinanceMarketFeedTest, OpenKlinesMakeNoBar) {
    auto& market = make();
    ASSERT_TRUE(market.subscribe_bars("BTCUSDT-LINEAR.BINANCE-1-MINUTE-LAST-EXTERNAL"));
    market.start();
    ASSERT_TRUE(run_until(context, [&] { return !market_server.received_on(0).empty(); }));
    std::string open(KLINE);
    open.replace(open.find(R"("x":true)"), 8, R"("x":false)");
    market_server.send(open);
    market_server.send(std::string(KLINE));
    ASSERT_TRUE(run_until(context, [&] { return market.stats().messages == 2; }));
    EXPECT_EQ(bars.size(), 1u);
}

TEST_F(BinanceMarketFeedTest, RejectsKeysItCannotServe) {
    auto& market = make();
    EXPECT_FALSE(market.subscribe_quotes("BTCUSDT-LINEAR.BYBIT"));
    EXPECT_FALSE(market.subscribe_quotes("BTCUSDT-SPOT.BINANCE"));
    EXPECT_FALSE(market.subscribe_bars("BTCUSDT-LINEAR.BINANCE-1-MINUTE-BID-EXTERNAL"));
    EXPECT_FALSE(market.subscribe_bars("BTCUSDT-LINEAR.BINANCE-2-MINUTE-LAST-EXTERNAL"));
    EXPECT_FALSE(market.subscribe_bars("not a bar type"));
    EXPECT_FALSE(market.unsubscribe_bars("BTCUSDT-LINEAR.BINANCE-1-MINUTE-LAST-EXTERNAL")); // never subscribed
}

TEST_F(BinanceMarketFeedTest, BooksOnlyOfDepthsBinanceServes) {
    book_depth = 7;
    auto& market = make();
    EXPECT_FALSE(market.subscribe_book("BTCUSDT-LINEAR.BINANCE"));
}

TEST_F(BinanceMarketFeedTest, CountsWhatItCannotUse) {
    auto& market = make();
    ASSERT_TRUE(market.subscribe_trades("ETHUSDT-LINEAR.BINANCE")); // not among the instruments loaded
    market.start();
    ASSERT_TRUE(run_until(context, [&] { return !market_server.received_on(0).empty(); }));

    std::string eth(AGG_TRADE);
    eth.replace(eth.find("BTCUSDT"), 7, "ETHUSDT");
    market_server.send(eth);
    market_server.send("not json");
    market_server.send(R"({"error":{"code":2,"msg":"Invalid request"},"id":2})");
    ASSERT_TRUE(run_until(context, [&] { return market.stats().messages == 3; }));
    EXPECT_EQ(market.stats().unconvertible, 1u);
    EXPECT_EQ(market.stats().unreadable, 1u);
    EXPECT_EQ(market.stats().rejected, 1u);
    EXPECT_TRUE(trades.empty());
}

TEST_F(BinanceMarketFeedTest, UnsubscribeAndReconnect) {
    auto& market = make();
    ASSERT_TRUE(market.subscribe_trades("BTCUSDT-LINEAR.BINANCE"));
    ASSERT_TRUE(market.subscribe_liquidations("BTCUSDT-LINEAR.BINANCE"));
    market.start();
    ASSERT_TRUE(run_until(context, [&] { return !market_server.received_on(0).empty(); }));

    ASSERT_TRUE(market.unsubscribe_trades("BTCUSDT-LINEAR.BINANCE"));
    ASSERT_TRUE(run_until(context, [&] { return market_server.received_on(0).size() == 2; }));
    EXPECT_EQ(market_server.received_on(0).back(), R"({"method":"UNSUBSCRIBE","params":["btcusdt@aggTrade"],"id":0})");

    market_server.drop();
    ASSERT_TRUE(run_until(context, [&] { return !market_server.received_on(1).empty(); }));
    EXPECT_EQ(market_server.received_on(1).front(), R"({"method":"SUBSCRIBE","params":["btcusdt@forceOrder"],"id":2})");
    EXPECT_EQ(market.stats().disconnects, 1u);
    EXPECT_EQ(public_server.connections(), 0u) << "nothing subscribed on the books' route";
}

TEST_F(BinanceMarketFeedTest, BooksStartFromASnapshotThenTheChangesKeptAndThoseThatFollow) {
    subscribe_book();
    // Changes come while the snapshot is fetched: one it already holds, one past it.
    public_server.send(depth(101, 103, 100));
    public_server.send(depth(104, 106, 103, "0.600"));
    ASSERT_TRUE(run_until(context, [&] { return feed->stats().messages == 3; }));
    EXPECT_TRUE(books.empty());

    answer_snapshot(snapshot(103));
    ASSERT_EQ(books.size(), 2u);
    EXPECT_TRUE(books[0].is_snapshot());
    EXPECT_EQ(books[0].sequence(), 103u);
    EXPECT_EQ(books[0].ts_venue(), 1796204246648ms);
    EXPECT_FALSE(books[1].is_snapshot());
    EXPECT_EQ(books[1].sequence(), 106u); // the one past the snapshot; the others it holds

    // Then each change that follows the one before.
    public_server.send(depth(107, 108, 106, "0.700"));
    ASSERT_TRUE(run_until(context, [&] { return books.size() == 3; }));

    scoof::OrderBook book(*scoof::InstrumentId::from("BTCUSDT-LINEAR.BINANCE"), 2, 3);
    for (const auto& deltas: books) {
        ASSERT_TRUE(book.apply(deltas));
    }
    EXPECT_EQ(book.best_bid()->price, Price(8600010, 2));
    EXPECT_EQ(book.levels(BookSide::Bid), 1u); // 85999.90 removed by the changes
    EXPECT_EQ(book.size_at(BookSide::Ask, Price(8600030, 2)), Quantity(700, 3));
    EXPECT_EQ(feed->stats().book_resyncs, 0u);
}

TEST_F(BinanceMarketFeedTest, AGapStartsTheBookAgainFromANewSnapshot) {
    subscribe_book();
    answer_snapshot(snapshot(99));
    ASSERT_EQ(books.size(), 2u); // the snapshot, and the change kept, which holds update 100

    public_server.send(depth(105, 106, 104)); // 101 to 104 went missing
    ASSERT_TRUE(run_until(context, [&] { return !snapshot_handlers.empty(); }));
    EXPECT_EQ(feed->stats().book_resyncs, 1u);
    EXPECT_EQ(books.size(), 2u);

    answer_snapshot(snapshot(110)); // newer than the change kept, which is passed over
    ASSERT_EQ(books.size(), 3u);
    EXPECT_TRUE(books.back().is_snapshot());
    EXPECT_EQ(books.back().sequence(), 110u);
}

TEST_F(BinanceMarketFeedTest, ASnapshotRefusedIsAskedForAgainAfterAWhile) {
    subscribe_book();
    answer_snapshot(R"({"code":-1003,"msg":"Too many requests."})", 429);
    EXPECT_TRUE(books.empty());
    // Asked for again once the delay is over, for the change kept.
    ASSERT_TRUE(run_until(context, [&] { return !snapshot_handlers.empty(); }));
    answer_snapshot(snapshot(100));
    EXPECT_EQ(books.size(), 1u);
    EXPECT_TRUE(books.front().is_snapshot());
}

TEST_F(BinanceMarketFeedTest, ReconnectingStartsBooksOver) {
    subscribe_book();
    answer_snapshot(snapshot(100));
    ASSERT_EQ(books.size(), 1u);

    public_server.drop();
    ASSERT_TRUE(run_until(context, [&] { return !public_server.received_on(1).empty(); }));
    // The first change of the new connection is kept for a new snapshot, though it follows.
    public_server.send(depth(101, 102, 100));
    ASSERT_TRUE(run_until(context, [&] { return !snapshot_handlers.empty(); }));
    EXPECT_EQ(books.size(), 1u);
    answer_snapshot(snapshot(101));
    ASSERT_EQ(books.size(), 3u);
    EXPECT_TRUE(books[1].is_snapshot());
}

TEST_F(BinanceMarketFeedTest, ASnapshotOfABookUnsubscribedFromIsDropped) {
    subscribe_book();
    ASSERT_TRUE(feed->unsubscribe_book("BTCUSDT-LINEAR.BINANCE"));
    answer_snapshot(snapshot(100));
    EXPECT_TRUE(books.empty());
}

TEST_F(BinanceMarketFeedTest, FundingRatesComeFromTheMarkPriceWhenTheyChange) {
    auto& market = make();
    ASSERT_TRUE(market.subscribe_funding("BTCUSDT-LINEAR.BINANCE"));
    market.start();
    ASSERT_TRUE(run_until(context, [&] { return !market_server.received_on(0).empty(); }));
    EXPECT_EQ(market_server.received_on(0).front(), R"({"method":"SUBSCRIBE","params":["btcusdt@markPrice@1s"],"id":1})");

    market_server.send(mark_price("0.00010000"));
    market_server.send(mark_price("0.00010000", "86100.0")); // the price alone moved
    market_server.send(mark_price("0.00012000"));
    ASSERT_TRUE(run_until(context, [&] { return market.stats().messages == 3; }));
    ASSERT_EQ(funding_rates.size(), 2u);
    EXPECT_EQ(funding_rates[0].rate(), Rate(10000, 8));
    EXPECT_EQ(funding_rates[0].funding_time(), 1796208000000ms);
    EXPECT_EQ(funding_rates[0].mark_price(), Price(8600012345, 5)); // as sent, finer than the tick
    EXPECT_EQ(funding_rates[1].rate(), Rate(12000, 8));
}

TEST_F(BinanceMarketFeedTest, ADatedFutureHasNoFunding) {
    auto& market = make();
    ASSERT_TRUE(market.subscribe_funding("BTCUSDT_261225-LINEAR.BINANCE"));
    market.start();
    ASSERT_TRUE(run_until(context, [&] { return !market_server.received_on(0).empty(); }));
    market_server.send(R"({"e":"markPriceUpdate","E":1,"s":"BTCUSDT_261225","p":"86100.0","i":"86000.0","P":"","r":"","T":0})");
    ASSERT_TRUE(run_until(context, [&] { return market.stats().messages == 1; }));
    run_for(context, 20ms);
    EXPECT_TRUE(funding_rates.empty());
    EXPECT_EQ(market.stats().unconvertible, 0u);
}
