// Runs BybitDataClient against Bybit itself: instruments over REST, quotes and trades over the
// public stream, and trades and bars of the past over REST, into a DataEngine; and MarketFeed's
// order books, kept in sync, and funding rates. Needs internet access; `ctest -LE network` skips it. Bybit blocks
// some regions; the test is skipped there.

#include <gtest/gtest.h>

#include <chrono>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <variant>
#include <vector>

#include "adapter/bybit/protocol/Endpoints.h"
#include "adapter/common/rest/RestFetch.h"
#include "connect/https/HttpsClient.h"
#include "connect/io/IOContext.h"
#include "engine/data/DataEngine.h"
#include "live/bybit/BybitDataClient.h"
#include "model/book/OrderBook.h"
#include "model/funding/FundingRate.h"

namespace {
    namespace api = scoof::bybit;
    using scoof::Bar;
    using scoof::QuoteTick;
    using scoof::TradeTick;
    using Engine = scoof::DataEngine<QuoteTick, TradeTick, Bar>;
    using namespace std::chrono_literals;
}

TEST(BybitDataClientNetworkTest, QuotesAndTradesReachTheEngine) {
    const scoof::io::IOContext context;
    auto http = scoof::https::HttpsClient::create(context, {.host = std::string(api::MAINNET_REST_HOST)});
    ASSERT_TRUE(http) << http.error().message();
    scoof::Instruments instruments;
    scoof::Currencies currencies;

    Engine::Bus bus;
    Engine engine(bus);
    auto client = std::make_unique<scoof::live::bybit::BybitDataClient<QuoteTick, TradeTick, Bar>>(
        context, scoof::adapter::fetch_with(*http), instruments, currencies, scoof::adapter::bybit::MarketFeedConfig{.categories = {api::Category::Linear}});
    const auto& feed = client->feed();
    ASSERT_TRUE(engine.register_client(std::move(client)));
    ASSERT_TRUE(engine.start());

    const scoof::CString<> key("BTCUSDT-LINEAR.BYBIT");
    const scoof::CString<> venue("BYBIT");
    ASSERT_TRUE(engine.execute(Engine::Subscribe{.type = Engine::DataType::of<QuoteTick>(), .key = key, .venue = venue}));
    ASSERT_TRUE(engine.execute(Engine::Subscribe{.type = Engine::DataType::of<TradeTick>(), .key = key, .venue = venue}));

    const auto deadline = std::chrono::steady_clock::now() + 45s;
    while (std::chrono::steady_clock::now() < deadline && (engine.last<QuoteTick>(key.view()) == nullptr || engine.last<TradeTick>(key.view()) == nullptr)) {
        static_cast<void>(context.poll());
        std::this_thread::sleep_for(1ms);
        if (feed.stats().disconnects > 0 && feed.stats().messages == 0) {
            break; // never got through
        }
    }
    if (!feed.ready() || feed.stats().messages == 0) {
        GTEST_SKIP() << "Bybit is not reachable from here";
    }

    const QuoteTick* quote = engine.last<QuoteTick>(key.view());
    ASSERT_NE(quote, nullptr) << "no quote";
    EXPECT_EQ(quote->bid().precision(), 2); // BTCUSDT's tick is 0.10
    EXPECT_LT(quote->bid(), quote->ask());
    const TradeTick* trade = engine.last<TradeTick>(key.view());
    ASSERT_NE(trade, nullptr) << "no trade";
    EXPECT_EQ(trade->size().precision(), 3);
    EXPECT_EQ(feed.stats().unconvertible, 0u);
    ASSERT_TRUE(engine.stop());
}

TEST(BybitDataClientNetworkTest, HistoryReachesTheEngine) {
    const scoof::io::IOContext context;
    auto http = scoof::https::HttpsClient::create(context, {.host = std::string(api::MAINNET_REST_HOST)});
    ASSERT_TRUE(http) << http.error().message();
    scoof::Instruments instruments;
    scoof::Currencies currencies;

    Engine::Bus bus;
    Engine engine(bus);
    auto client = std::make_unique<scoof::live::bybit::BybitDataClient<QuoteTick, TradeTick, Bar>>(
        context, scoof::adapter::fetch_with(*http), instruments, currencies, scoof::adapter::bybit::MarketFeedConfig{.categories = {api::Category::Linear}});
    const auto& feed = client->feed();
    ASSERT_TRUE(engine.register_client(std::move(client)));
    ASSERT_TRUE(engine.start());

    // Asked before the instruments are loaded: answered once they are.
    const scoof::CString<> venue("BYBIT");
    std::vector<Bar> bars;
    std::size_t trades = 0;
    int answers = 0;
    ASSERT_TRUE(engine.request({.type = Engine::DataType::of<Bar>(), .key = scoof::CString<>("BTCUSDT-LINEAR.BYBIT-1-MINUTE-LAST-EXTERNAL"), .limit = 1500, .venue = venue},
                               [&](Engine::RequestId, const std::span<const Engine::Data> data) {
                                   ++answers;
                                   for (const auto& item: data) {
                                       bars.push_back(std::get<Bar>(item));
                                   }
                               }));
    ASSERT_TRUE(engine.request({.type = Engine::DataType::of<TradeTick>(), .key = scoof::CString<>("BTCUSDT-LINEAR.BYBIT"), .limit = 100, .venue = venue},
                               [&](Engine::RequestId, const std::span<const Engine::Data> data) {
                                   ++answers;
                                   trades = data.size();
                               }));

    const auto deadline = std::chrono::steady_clock::now() + 45s;
    while (std::chrono::steady_clock::now() < deadline && answers < 2) {
        static_cast<void>(context.poll());
        std::this_thread::sleep_for(1ms);
    }
    if (!feed.ready()) {
        GTEST_SKIP() << "Bybit is not reachable from here";
    }
    ASSERT_EQ(answers, 2);
    ASSERT_EQ(bars.size(), 1500u); // two pages
    for (std::size_t i = 1; i < bars.size(); ++i) {
        ASSERT_EQ(bars[i].ts_venue() - bars[i - 1].ts_venue(), 1min) << "at " << i;
    }
    EXPECT_EQ(trades, 100u);
    ASSERT_TRUE(engine.stop());
}

TEST(BybitDataClientNetworkTest, OrderBooksStayInSync) {
    const scoof::io::IOContext context;
    auto http = scoof::https::HttpsClient::create(context, {.host = std::string(api::MAINNET_REST_HOST)});
    ASSERT_TRUE(http) << http.error().message();
    scoof::Instruments instruments;
    scoof::Currencies currencies;

    // A book kept from the deltas, as a subscriber keeps one: each applies.
    std::optional<scoof::OrderBook> book;
    std::size_t refused = 0;
    scoof::adapter::bybit::MarketFeed feed(context, scoof::adapter::fetch_with(*http), instruments, currencies,
                                           scoof::adapter::bybit::MarketFeedConfig{.categories = {api::Category::Linear}},
                                           scoof::adapter::bybit::MarketFeedCallbacks{.on_book = [&](const scoof::OrderBookDeltas& deltas) {
                                               if (!book) {
                                                   book.emplace(deltas.instrument_id(), deltas.price_precision(), deltas.size_precision());
                                               }
                                               refused += book->apply(deltas) ? 0 : 1;
                                           }});
    ASSERT_TRUE(feed.subscribe_book("BTCUSDT-LINEAR.BYBIT"));
    feed.start();

    const auto deadline = std::chrono::steady_clock::now() + 45s;
    while (std::chrono::steady_clock::now() < deadline && feed.stats().books < 200) {
        static_cast<void>(context.poll());
        std::this_thread::sleep_for(1ms);
        if (feed.stats().disconnects > 0 && feed.stats().messages == 0) {
            break; // never got through
        }
    }
    if (!feed.ready() || feed.stats().messages == 0) {
        GTEST_SKIP() << "Bybit is not reachable from here";
    }
    feed.stop();

    EXPECT_GE(feed.stats().books, 200u);
    EXPECT_EQ(feed.stats().book_resyncs, 0u);
    EXPECT_EQ(feed.stats().unconvertible, 0u);
    EXPECT_EQ(refused, 0u);
    ASSERT_TRUE(book);
    EXPECT_GT(book->levels(scoof::BookSide::Bid), 10u);
    EXPECT_GT(book->levels(scoof::BookSide::Ask), 10u);
    EXPECT_FALSE(book->crossed());
}

// A key of no instrument Bybit lists, among good ones in one request, which Bybit refuses whole:
// the good ones are served, the other dropped.
TEST(BybitDataClientNetworkTest, ATopicBybitHasNotIsDropped) {
    const scoof::io::IOContext context;
    auto http = scoof::https::HttpsClient::create(context, {.host = std::string(api::MAINNET_REST_HOST)});
    ASSERT_TRUE(http) << http.error().message();
    scoof::Instruments instruments;
    scoof::Currencies currencies;

    std::size_t quotes = 0;
    std::vector<std::string> refused;
    scoof::adapter::bybit::MarketFeed feed(context, scoof::adapter::fetch_with(*http), instruments, currencies,
                                           scoof::adapter::bybit::MarketFeedConfig{.categories = {api::Category::Linear}},
                                           scoof::adapter::bybit::MarketFeedCallbacks{
                                               .on_quote = [&](const QuoteTick&) { ++quotes; },
                                               .on_refused = [&](const std::string_view topic) { refused.emplace_back(topic); },
                                           });
    ASSERT_TRUE(feed.subscribe_quotes("BTCUSDT-LINEAR.BYBIT"));
    ASSERT_TRUE(feed.subscribe_quotes("NOSUCHUSDT-LINEAR.BYBIT"));
    feed.start();

    const auto deadline = std::chrono::steady_clock::now() + 45s;
    while (std::chrono::steady_clock::now() < deadline && (quotes < 5 || refused.empty())) {
        static_cast<void>(context.poll());
        std::this_thread::sleep_for(1ms);
        if (feed.stats().disconnects > 0 && feed.stats().messages == 0) {
            break; // never got through
        }
    }
    if (!feed.ready() || feed.stats().messages == 0) {
        GTEST_SKIP() << "Bybit is not reachable from here";
    }
    feed.stop();
    EXPECT_GE(quotes, 5u);
    EXPECT_EQ(refused, (std::vector<std::string>{"orderbook.1.NOSUCHUSDT"}));
}

// BTCUSDT's funding rate, from its ticker, which Bybit pushes a few times a second: the rate is
// passed on at first, and then only when it changes, which within the test it seldom does.
TEST(BybitDataClientNetworkTest, FundingRatesComeFromTheTicker) {
    const scoof::io::IOContext context;
    auto http = scoof::https::HttpsClient::create(context, {.host = std::string(api::MAINNET_REST_HOST)});
    ASSERT_TRUE(http) << http.error().message();
    scoof::Instruments instruments;
    scoof::Currencies currencies;

    std::vector<scoof::FundingRate> rates;
    scoof::adapter::bybit::MarketFeed feed(context, scoof::adapter::fetch_with(*http), instruments, currencies,
                                           scoof::adapter::bybit::MarketFeedConfig{.categories = {api::Category::Linear}},
                                           scoof::adapter::bybit::MarketFeedCallbacks{.on_funding = [&](const scoof::FundingRate& rate) { rates.push_back(rate); }});
    ASSERT_TRUE(feed.subscribe_funding("BTCUSDT-LINEAR.BYBIT"));
    feed.start();

    // The first rate, then 20 seconds of the ticker's pushes.
    auto deadline = std::chrono::steady_clock::now() + 45s;
    bool first = false;
    while (std::chrono::steady_clock::now() < deadline) {
        static_cast<void>(context.poll());
        std::this_thread::sleep_for(1ms);
        if (!first && !rates.empty()) {
            first = true;
            deadline = std::chrono::steady_clock::now() + 20s;
        }
        if (feed.stats().disconnects > 0 && feed.stats().messages == 0) {
            break; // never got through
        }
    }
    if (!feed.ready() || feed.stats().messages == 0) {
        GTEST_SKIP() << "Bybit is not reachable from here";
    }
    feed.stop();

    ASSERT_FALSE(rates.empty()) << "no funding rate";
    const scoof::FundingRate& rate = rates.front();
    EXPECT_EQ(rate.instrument_id().value(), "BTCUSDT-LINEAR.BYBIT");
    // Bybit caps BTCUSDT's rate well inside 1%; it is charged at the next funding time, within
    // eight hours, as Bybit's forecast until then.
    const auto cap = rescale(scoof::Rate(1, 2), rate.rate().precision()); // 1%, at the rate's precision: Fixed<> compares only at one
    ASSERT_TRUE(cap);
    EXPECT_LT(scoof::abs(rate.rate()), *cap);
    EXPECT_GT(rate.funding_time(), rate.ts_venue());
    EXPECT_LE(rate.funding_time() - rate.ts_venue(), 8h);
    EXPECT_FALSE(rate.is_settled());
    ASSERT_TRUE(rate.mark_price());
    EXPECT_GT(rate.mark_price()->raw(), 0);
    // Most pushes move the prices alone, which are not passed on.
    EXPECT_GT(feed.stats().messages, 20u);
    EXPECT_LT(rates.size(), feed.stats().messages / 4);
    EXPECT_EQ(feed.stats().funding_rates, rates.size());
    EXPECT_EQ(feed.stats().unreadable, 0u);
    EXPECT_EQ(feed.stats().unconvertible, 0u);
    EXPECT_EQ(feed.stats().rejected, 0u);
}
