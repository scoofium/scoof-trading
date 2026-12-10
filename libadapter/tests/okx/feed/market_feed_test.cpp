#include <gtest/gtest.h>

#include <chrono>
#include <format>
#include <optional>
#include <string>
#include <vector>

#include "WsTestServer.h"
#include "adapter/okx/feed/MarketFeed.h"
#include "adapter/okx/feed/StreamKind.h"
#include "model/book/OrderBook.h"
#include "adapter/okx/protocol/Endpoints.h"
#include "support/adapter_test_utils.h"
#include "support/recorded_outage.h"
#include "support/okx_test_data.h"

namespace {
    namespace api = scoof::okx;
    namespace data = scoof::adapter::okx::test;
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
    using scoof::adapter::okx::MarketFeed;
    using scoof::adapter::okx::MarketFeedConfig;
    using scoof::adapter::test::run_for;
    using scoof::adapter::test::RecordedOutage;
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

    // The channel's push of every swap: a long of BTC-USDT-SWAP in long/short mode, 2.5
    // contracts, a short in one-way mode, and one of another swap.
    constexpr std::string_view LIQUIDATIONS = R"({"arg":{"channel":"liquidation-orders","instType":"SWAP"},
        "data":[{"details":[{"bkLoss":"0","bkPx":"64000.1","ccy":"","posSide":"long","side":"sell","sz":"2.5","ts":"1700000000200"},
                            {"bkLoss":"0","bkPx":"66000.5","ccy":"","posSide":"net","side":"buy","sz":"1","ts":"1700000000300"}],
                 "instFamily":"BTC-USDT","instId":"BTC-USDT-SWAP","instType":"SWAP","uly":"BTC-USDT"},
                {"details":[{"bkLoss":"0","bkPx":"3000","ccy":"","posSide":"short","side":"buy","sz":"7","ts":"1700000000400"}],
                 "instFamily":"ETH-USDT","instId":"ETH-USDT-SWAP","instType":"SWAP","uly":"ETH-USDT"}]})";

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
                         instruments, currencies, config(),
                         scoof::adapter::okx::MarketFeedCallbacks{
                             .on_quote = [this](const QuoteTick& quote) { quotes.push_back(quote); },
                             .on_trade = [this](const TradeTick& trade) { trades.push_back(trade); },
                             .on_bar = [this](const Bar& bar) { bars.push_back(bar); },
                             .on_book = [this](const OrderBookDeltas& deltas) { books.push_back(deltas); },
                             .on_funding = [this](const FundingRate& funding) { funding_rates.push_back(funding); },
                             .on_liquidation = [this](const Liquidation& liquidation) { liquidations.push_back(liquidation); },
                             .on_refused = [this](const std::string_view topic) { refused.emplace_back(topic); },
                             .on_disconnected = [this](const FeedOutage& outage) { disconnected.emplace_back(outage); },
                             .on_reconnected = [this](const FeedOutage& outage) { reconnected.emplace_back(outage); },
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
        int fetches = 0;
        std::vector<QuoteTick> quotes;
        std::vector<TradeTick> trades;
        std::vector<Bar> bars;
        std::vector<OrderBookDeltas> books;
        std::vector<FundingRate> funding_rates;
        std::vector<Liquidation> liquidations;
        std::vector<std::string> refused;
        std::vector<RecordedOutage> disconnected;
        std::vector<RecordedOutage> reconnected;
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
    EXPECT_EQ(frames[0], R"({"id":"1","op":"subscribe","args":[{"channel":"bbo-tbt","instId":"BTC-USDT-SWAP"}]})");
    EXPECT_EQ(frames[1], R"({"id":"1","op":"subscribe","args":[{"channel":"candle1m","instId":"BTC-USDT-SWAP"},{"channel":"trades-all","instId":"BTC-USDT-SWAP"}]})");

    server.send(std::string(BBO));
    server.send(std::string(TRADE));
    server.send(std::string(CANDLES));
    ASSERT_TRUE(run_until(context, [&] { return !quotes.empty() && !trades.empty() && !bars.empty(); }));

    // Contracts of 0.01 BTC, in BTC.
    const auto& quote = quotes.front();
    EXPECT_EQ(quote.instrument_id().value(), "BTC-USDT-SWAP.OKX");
    EXPECT_EQ(quote.bid(), Price(650001, 1));
    EXPECT_EQ(quote.ask(), Price(650005, 1));
    EXPECT_EQ(quote.bid_size(), Quantity(120, 3));
    EXPECT_EQ(quote.ask_size(), Quantity(30, 3));
    EXPECT_EQ(quote.ts_venue(), 1700000000000ms);
    EXPECT_EQ(quote.ts_local(), NOW);

    const auto& trade = trades.front();
    EXPECT_EQ(trade.size(), Quantity(25, 3));
    EXPECT_EQ(trade.price(), Price(650002, 1));
    EXPECT_EQ(trade.aggressor(), scoof::AggressorSide::Seller);
    EXPECT_EQ(trade.trade_id(), "777");

    // Only the closed candle; its volume in BTC, timed when it closed.
    ASSERT_EQ(bars.size(), 1u);
    EXPECT_EQ(bars[0].bar_type().to_string(), "BTC-USDT-SWAP.OKX-1-MINUTE-LAST-EXTERNAL");
    EXPECT_EQ(bars[0].close(), Price(650050, 1));
    EXPECT_EQ(bars[0].volume(), Quantity(3000, 3));
    EXPECT_EQ(bars[0].ts_venue(), 1700000100000ms);

    const auto& stats = market.stats();
    EXPECT_EQ(stats.quotes, 1u);
    EXPECT_EQ(stats.trades, 1u);
    EXPECT_EQ(stats.bars, 1u);
    EXPECT_EQ(stats.unconvertible, 0u);
}

TEST_F(OkxMarketFeedTest, InverseContractsAreNotLoadedSoGiveNoData) {
    auto& market = make();
    ASSERT_TRUE(market.subscribe_quotes("BTC-USD-SWAP.OKX"));
    ASSERT_TRUE(market.subscribe_quotes("BTC-USDT-SWAP.OKX"));
    market.start();
    ASSERT_TRUE(run_until(context, [&] { return received().size() == 1; }));
    EXPECT_EQ(instruments.find("BTC-USD-SWAP.OKX"), nullptr);
    std::string inverse(BBO);
    inverse.replace(inverse.find("BTC-USDT-SWAP"), 13, "BTC-USD-SWAP");
    server.send(inverse);
    server.send(std::string(BBO)); // after it, on the same connection
    ASSERT_TRUE(run_until(context, [&] { return !quotes.empty(); }));
    ASSERT_EQ(quotes.size(), 1u);
    EXPECT_EQ(quotes.front().instrument_id().value(), "BTC-USDT-SWAP.OKX");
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

// "books": a snapshot, then updates numbered from it.
constexpr std::string_view BOOK_SNAPSHOT = R"({"arg":{"channel":"books","instId":"BTC-USDT-SWAP"},"action":"snapshot",
    "data":[{"asks":[["65000.5","3","0","2"]],"bids":[["65000.1","12","0","5"],["65000.0","4","0","1"]],"ts":"1700000000000",
             "checksum":-855196043,"prevSeqId":-1,"seqId":123}]})";

// Deletes the bid at 65000.0 and adds an ask at 65001.0; or, without levels, changes nothing.
std::string book_update(const int previous, const int sequence, const bool levels = true) {
    return std::format(R"({{"arg":{{"channel":"books","instId":"BTC-USDT-SWAP"}},"action":"update",
        "data":[{{"asks":{},"bids":{},"ts":"1700000000100","checksum":1,"prevSeqId":{},"seqId":{}}}]}})",
                       levels ? R"([["65001.0","2","0","1"]])" : "[]", levels ? R"([["65000.0","0","0","0"]])" : "[]", previous, sequence);
}

TEST_F(OkxMarketFeedTest, KeepsOrderBooksFromASnapshotAndItsUpdates) {
    auto& market = make();
    ASSERT_TRUE(market.subscribe_book("BTC-USDT-SWAP.OKX"));
    market.start();
    ASSERT_TRUE(run_until(context, [&] { return received().size() == 1; }));
    EXPECT_EQ(received().front(), R"({"id":"1","op":"subscribe","args":[{"channel":"books","instId":"BTC-USDT-SWAP"}]})");

    server.send(std::string(BOOK_SNAPSHOT));
    server.send(book_update(123, 123, false)); // still alive, nothing changed
    server.send(book_update(123, 124));
    ASSERT_TRUE(run_until(context, [&] { return books.size() == 2; }));
    EXPECT_TRUE(books[0].is_snapshot());
    EXPECT_EQ(books[0].sequence(), 123u);
    EXPECT_EQ(books[0].ts_venue(), 1700000000000ms);
    EXPECT_EQ(books[0].ts_local(), NOW);
    EXPECT_FALSE(books[1].is_snapshot());
    EXPECT_EQ(books[1].sequence(), 124u);

    // Contracts of 0.01 BTC, in BTC.
    scoof::OrderBook book(*scoof::InstrumentId::from("BTC-USDT-SWAP.OKX"), 1, 3);
    ASSERT_TRUE(book.apply(books[0]));
    EXPECT_EQ(book.best_bid()->size, Quantity(120, 3));
    ASSERT_TRUE(book.apply(books[1]));
    EXPECT_EQ(book.levels(BookSide::Bid), 1u);
    EXPECT_EQ(book.levels(BookSide::Ask), 2u);
    EXPECT_EQ(book.size_at(BookSide::Ask, Price(650010, 1)), Quantity(20, 3));
    EXPECT_EQ(market.stats().books, 2u);
    EXPECT_EQ(market.stats().book_resyncs, 0u);
}

TEST_F(OkxMarketFeedTest, ABookOutOfSyncIsSubscribedToAgainForASnapshot) {
    auto& market = make();
    ASSERT_TRUE(market.subscribe_book("BTC-USDT-SWAP.OKX"));
    market.start();
    ASSERT_TRUE(run_until(context, [&] { return received().size() == 1; }));
    server.send(std::string(BOOK_SNAPSHOT));
    server.send(book_update(130, 131)); // 124 to 130 went missing
    ASSERT_TRUE(run_until(context, [&] { return received().size() == 3; }));
    EXPECT_EQ(received()[1], R"({"op":"unsubscribe","args":[{"channel":"books","instId":"BTC-USDT-SWAP"}]})");
    EXPECT_EQ(received()[2], R"({"id":"2","op":"subscribe","args":[{"channel":"books","instId":"BTC-USDT-SWAP"}]})");
    EXPECT_EQ(market.stats().book_resyncs, 1u);

    // Until the snapshot, updates are dropped, and ask for nothing more.
    server.send(book_update(131, 132));
    server.send(std::string(BOOK_SNAPSHOT));
    ASSERT_TRUE(run_until(context, [&] { return books.size() == 2; }));
    EXPECT_TRUE(books.back().is_snapshot());
    EXPECT_EQ(market.stats().book_resyncs, 1u);
    EXPECT_EQ(received().size(), 3u);
}

TEST_F(OkxMarketFeedTest, ABookMissingAnUpdateItCouldNotTakeIsSubscribedToAgain) {
    auto& market = make();
    ASSERT_TRUE(market.subscribe_book("BTC-USDT-SWAP.OKX"));
    market.start();
    ASSERT_TRUE(run_until(context, [&] { return received().size() == 1; }));
    server.send(std::string(BOOK_SNAPSHOT));
    // A price finer than the tick, which the book cannot take: it is an update short.
    server.send(R"({"arg":{"channel":"books","instId":"BTC-USDT-SWAP"},"action":"update",
        "data":[{"asks":[["65001.05","2","0","1"]],"bids":[],"ts":"1700000000100","checksum":1,"prevSeqId":123,"seqId":124}]})");
    ASSERT_TRUE(run_until(context, [&] { return received().size() == 3; }));
    EXPECT_EQ(received()[1], R"({"op":"unsubscribe","args":[{"channel":"books","instId":"BTC-USDT-SWAP"}]})");
    EXPECT_EQ(received()[2], R"({"id":"2","op":"subscribe","args":[{"channel":"books","instId":"BTC-USDT-SWAP"}]})");
    EXPECT_EQ(market.stats().book_resyncs, 1u);
    EXPECT_EQ(market.stats().unconvertible, 1u);

    server.send(std::string(BOOK_SNAPSHOT));
    ASSERT_TRUE(run_until(context, [&] { return books.size() == 2; }));
    EXPECT_TRUE(books.back().is_snapshot());
}

TEST_F(OkxMarketFeedTest, BooksOfTheQuotesChannelAreNotKept) {
    auto& market = make();
    EXPECT_FALSE(market.subscribe_book("BTCUSDT-LINEAR.BYBIT"));
    ASSERT_TRUE(market.subscribe_book("BTC-USDT-SWAP.OKX"));
    ASSERT_TRUE(market.unsubscribe_book("BTC-USDT-SWAP.OKX"));
    feed.reset();

    auto bbo = config();
    bbo.book_depth = api::BookDepth::Bbo;
    feed.emplace(context, [](std::string, FetchHandler) {}, instruments, currencies, bbo, scoof::adapter::okx::MarketFeedCallbacks{});
    EXPECT_FALSE(feed->subscribe_book("BTC-USDT-SWAP.OKX"));
}

// OKX refuses only the channel it has not, by the request's id.
std::string refusal(const std::string_view id, const std::string_view inst_id) {
    return std::format(R"({{"event":"error","id":"{}","code":"60018","msg":"Subscribe failed, wrong URL or channel:bbo-tbt,instId:{} doesn't exist.","connId":"a"}})",
                       id, inst_id);
}

TEST_F(OkxMarketFeedTest, AChannelOkxHasNotIsDroppedAndTheRestServed) {
    auto& market = make();
    ASSERT_TRUE(market.subscribe_quotes("BTC-USDT-SWAP.OKX"));
    ASSERT_TRUE(market.subscribe_quotes("NOSUCH-USDT-SWAP.OKX"));
    market.start();
    ASSERT_TRUE(run_until(context, [&] { return received().size() == 1; }));
    EXPECT_EQ(received().front(),
              R"({"id":"1","op":"subscribe","args":[{"channel":"bbo-tbt","instId":"BTC-USDT-SWAP"},{"channel":"bbo-tbt","instId":"NOSUCH-USDT-SWAP"}]})");

    server.send(refusal("1", "NOSUCH-USDT-SWAP"));
    ASSERT_TRUE(run_until(context, [&] { return received().size() == 3; }));
    EXPECT_EQ(received()[2], R"({"id":"3","op":"subscribe","args":[{"channel":"bbo-tbt","instId":"NOSUCH-USDT-SWAP"}]})");
    server.send(refusal("3", "NOSUCH-USDT-SWAP"));
    server.send(std::string(BBO));
    ASSERT_TRUE(run_until(context, [&] { return !quotes.empty(); }));
    EXPECT_EQ(refused, (std::vector<std::string>{"bbo-tbt:NOSUCH-USDT-SWAP"}));
    EXPECT_EQ(market.stats().refused_topics, 1u);
}

// BTC-USDT-SWAP's funding, as OKX pushes it every 30 to 90 seconds: `rate` charged at `funding_time`.
std::string funding_push(const std::string_view rate, const std::string_view funding_time, const std::string_view ts) {
    return std::format(R"({{"arg":{{"channel":"funding-rate","instId":"BTC-USDT-SWAP"}},
        "data":[{{"formulaType":"noRate","fundingRate":"{}","fundingTime":"{}","impactValue":"","instId":"BTC-USDT-SWAP",
                  "instType":"SWAP","interestRate":"","maxFundingRate":"0.00375","method":"current_period","minFundingRate":"-0.00375",
                  "nextFundingRate":"","nextFundingTime":"1700755200000","premium":"0.0001","settFundingRate":"0.00017",
                  "settState":"settled","ts":"{}"}}]}})",
                       rate, funding_time, ts);
}

TEST_F(OkxMarketFeedTest, FundingRatesArePassedOnWhenTheyChange) {
    auto& market = make();
    ASSERT_TRUE(market.subscribe_funding("BTC-USDT-SWAP.OKX"));
    market.start();
    ASSERT_TRUE(run_until(context, [&] { return received().size() == 1; }));
    EXPECT_EQ(received().front(), R"({"id":"1","op":"subscribe","args":[{"channel":"funding-rate","instId":"BTC-USDT-SWAP"}]})");

    server.send(funding_push("0.0001875391284828", "1700726400000", "1700724675402"));
    server.send(funding_push("0.0001875391284828", "1700726400000", "1700724735402")); // the same, a minute on
    server.send(funding_push("0.00019", "1700726400000", "1700724795402"));
    ASSERT_TRUE(run_until(context, [&] { return funding_rates.size() == 2; }));
    run_for(context, 50ms);
    ASSERT_EQ(funding_rates.size(), 2u);

    const auto& first = funding_rates[0];
    EXPECT_EQ(first.instrument_id().value(), "BTC-USDT-SWAP.OKX");
    EXPECT_EQ(first.rate(), scoof::Rate(1875391284828, 16));
    EXPECT_EQ(first.funding_time(), 1700726400000ms);
    EXPECT_FALSE(first.mark_price());
    EXPECT_EQ(first.ts_venue(), 1700724675402ms);
    EXPECT_EQ(funding_rates[1].rate(), scoof::Rate(19, 5));
    EXPECT_EQ(market.stats().funding_rates, 2u);
}

TEST_F(OkxMarketFeedTest, OnlySwapsHaveFunding) {
    auto& market = make();
    EXPECT_FALSE(market.subscribe_funding("BTC-USDT.OKX"));
    EXPECT_FALSE(market.subscribe_funding("BTC-USD-241227.OKX"));
    EXPECT_FALSE(market.subscribe_funding("BTC-USDT-SWAP.BYBIT"));
    EXPECT_FALSE(market.unsubscribe_funding("BTC-USDT.OKX"));
    EXPECT_TRUE(market.subscribe_funding("BTC-USD-SWAP.OKX"));
}

TEST_F(OkxMarketFeedTest, LiquidationsOfTheInstrumentsSubscribedToArePassedOn) {
    auto& market = make();
    ASSERT_TRUE(market.subscribe_liquidations("BTC-USDT-SWAP.OKX"));
    ASSERT_TRUE(market.subscribe_liquidations("BTC-USD-SWAP.OKX")); // of the same type: one subscription
    market.start();
    ASSERT_TRUE(run_until(context, [&] { return received().size() == 1; }));
    EXPECT_EQ(received().front(), R"({"id":"1","op":"subscribe","args":[{"channel":"liquidation-orders","instType":"SWAP"}]})");

    server.send(std::string(LIQUIDATIONS));
    ASSERT_TRUE(run_until(context, [&] { return market.stats().messages == 1; }));
    ASSERT_EQ(liquidations.size(), 2u);
    const auto& first = liquidations[0];
    EXPECT_EQ(first.instrument_id().value(), "BTC-USDT-SWAP.OKX");
    EXPECT_EQ(first.side(), PositionSide::Long);
    EXPECT_EQ(first.price(), Price(640001, 1));
    EXPECT_EQ(first.size(), Quantity(25, 3)); // 2.5 contracts of 0.01 BTC
    EXPECT_EQ(first.ts_venue(), 1700000000200ms);
    EXPECT_EQ(first.ts_local(), NOW);
    EXPECT_EQ(liquidations[1].side(), PositionSide::Short); // one-way mode: closed by a buy
    EXPECT_EQ(market.stats().liquidations, 2u);
    EXPECT_EQ(market.stats().unconvertible, 0u); // ETH-USDT-SWAP's was not asked for, so is no failure

    // The type's subscription goes with its last instrument.
    ASSERT_TRUE(market.unsubscribe_liquidations("BTC-USDT-SWAP.OKX"));
    run_for(context, 50ms);
    EXPECT_EQ(received().size(), 1u);
    ASSERT_TRUE(market.unsubscribe_liquidations("BTC-USD-SWAP.OKX"));
    ASSERT_TRUE(run_until(context, [&] { return received().size() == 2; }));
    EXPECT_EQ(received()[1], R"({"op":"unsubscribe","args":[{"channel":"liquidation-orders","instType":"SWAP"}]})");
}

TEST_F(OkxMarketFeedTest, OnlySwapsHaveLiquidations) {
    auto& market = make();
    EXPECT_FALSE(market.subscribe_liquidations("BTC-USDT.OKX"));
    EXPECT_FALSE(market.subscribe_liquidations("BTC-USD-241227-50000-C.OKX"));
    EXPECT_FALSE(market.subscribe_liquidations("BTC-USDT-SWAP.BYBIT"));
    EXPECT_FALSE(market.unsubscribe_liquidations("BTC-USDT.OKX"));
    // Dated futures are not modelled, so none are followed.
    EXPECT_FALSE(market.subscribe_liquidations("BTC-USDT-241227.OKX"));
    EXPECT_TRUE(market.subscribe_liquidations("BTC-USDT-SWAP.OKX"));
}

TEST_F(OkxMarketFeedTest, AnOutageTellsOfTheLiquidationsOfEachInstrumentOnTheTypesChannel) {
    auto& market = make();
    ASSERT_TRUE(market.subscribe_liquidations("BTC-USDT-SWAP.OKX"));
    ASSERT_TRUE(market.subscribe_liquidations("BTC-USD-SWAP.OKX"));
    ASSERT_TRUE(market.subscribe_liquidations("ETH-USDT-SWAP.OKX"));
    ASSERT_TRUE(market.unsubscribe_liquidations("ETH-USDT-SWAP.OKX"));
    market.start();
    ASSERT_TRUE(run_until(context, [&] { return !received().empty(); }));

    server.drop();
    ASSERT_TRUE(run_until(context, [&] { return !reconnected.empty(); }));
    const std::vector<FeedSubscription> lost{
        {.data = FeedData::Liquidations, .key = "BTC-USD-SWAP.OKX"},
        {.data = FeedData::Liquidations, .key = "BTC-USDT-SWAP.OKX"},
    };
    ASSERT_EQ(disconnected.size(), 1u);
    EXPECT_EQ(disconnected[0].subscriptions, lost);
}

TEST(StreamKindTest, NamesEachStream) {
    EXPECT_EQ(to_string(scoof::adapter::okx::StreamKind::Public), "public");
    EXPECT_EQ(std::format("{} stream", scoof::adapter::okx::StreamKind::Business), "business stream");
}

TEST_F(OkxMarketFeedTest, ALostConnectionIsToldWithWhatItCarriedAndAgainOnceItIsBack) {
    auto& market = make();
    // All on the public stream, so on the server's one connection.
    ASSERT_TRUE(market.subscribe_quotes("BTC-USDT-SWAP.OKX"));
    ASSERT_TRUE(market.subscribe_book("BTC-USDT-SWAP.OKX"));
    ASSERT_TRUE(market.subscribe_funding("BTC-USDT-SWAP.OKX"));
    market.start();
    ASSERT_TRUE(run_until(context, [&] { return !received().empty(); }));
    EXPECT_TRUE(disconnected.empty());

    server.drop();
    ASSERT_TRUE(run_until(context, [&] { return !reconnected.empty(); }));
    const std::vector<FeedSubscription> lost{
        {.data = FeedData::Quotes, .key = "BTC-USDT-SWAP.OKX"},
        {.data = FeedData::Book, .key = "BTC-USDT-SWAP.OKX"},
        {.data = FeedData::Funding, .key = "BTC-USDT-SWAP.OKX"},
    };
    ASSERT_EQ(disconnected.size(), 1u);
    EXPECT_EQ(disconnected[0].stream, "public");
    EXPECT_EQ(disconnected[0].since, NOW);
    EXPECT_FALSE(disconnected[0].until);
    EXPECT_EQ(disconnected[0].subscriptions, lost);
    ASSERT_EQ(reconnected.size(), 1u);
    EXPECT_EQ(reconnected[0].stream, "public");
    EXPECT_EQ(reconnected[0].until, NOW);
    EXPECT_EQ(reconnected[0].subscriptions, lost);
}

TEST_F(OkxMarketFeedTest, AStopIsNoOutage) {
    auto& market = make();
    ASSERT_TRUE(market.subscribe_quotes("BTC-USDT-SWAP.OKX"));
    market.start();
    ASSERT_TRUE(run_until(context, [&] { return !received().empty(); }));

    market.stop();
    market.start();
    ASSERT_TRUE(run_until(context, [&] { return server.connections() == 2 && !server.received_on(1).empty(); }));
    run_for(context, 50ms);
    EXPECT_TRUE(disconnected.empty());
    EXPECT_TRUE(reconnected.empty());
}
