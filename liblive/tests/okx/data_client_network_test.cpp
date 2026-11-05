// Runs OkxDataClient against OKX itself: instruments over REST, quotes and trades over its
// streams, and trades and bars of the past over REST, into a DataEngine; and MarketFeed's order
// books, kept in sync, and funding rates. Needs internet access; `ctest -LE network` skips it. OKX blocks some
// regions; the test is skipped there.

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

#include "adapter/common/rest/RestFetch.h"
#include "connect/https/HttpsClient.h"
#include "engine/data/DataEngine.h"
#include "io/IOContext.h"
#include "live/okx/OkxDataClient.h"
#include "model/book/OrderBook.h"
#include "model/funding/FundingRate.h"
#include "protocol/okx/Endpoints.h"

namespace {
    namespace api = scoof::okx;
    using scoof::Bar;
    using scoof::QuoteTick;
    using scoof::TradeTick;
    using Engine = scoof::DataEngine<QuoteTick, TradeTick, Bar>;
    using namespace std::chrono_literals;

    class OkxDataClientNetworkTest: public testing::Test {
    protected:
        void SetUp() override {
            auto created = scoof::https::HttpsClient::create(context, {.host = std::string(api::REST_HOST)});
            ASSERT_TRUE(created) << created.error().message();
            http.emplace(std::move(*created));
            auto made = std::make_unique<scoof::live::okx::OkxDataClient<QuoteTick, TradeTick, Bar>>(
                context, scoof::adapter::fetch_with(*http), instruments, currencies, sizes, scoof::adapter::okx::MarketFeedConfig{.inst_types = {api::InstType::Swap}});
            client = made.get();
            ASSERT_TRUE(engine.register_client(std::move(made)));
            ASSERT_TRUE(engine.start());
        }

        // Polls until `done()`, or 45 seconds.
        template<typename Done>
        void run_until(Done&& done) {
            const auto deadline = std::chrono::steady_clock::now() + 45s;
            while (std::chrono::steady_clock::now() < deadline && !done()) {
                static_cast<void>(context.poll());
                std::this_thread::sleep_for(1ms);
            }
        }

        scoof::io::IOContext context;
        std::optional<scoof::https::HttpsClient> http;
        scoof::Instruments instruments;
        scoof::Currencies currencies;
        scoof::adapter::okx::ContractSizes sizes;
        Engine::Bus bus;
        Engine engine{bus};
        scoof::live::okx::OkxDataClient<QuoteTick, TradeTick, Bar>* client = nullptr;
        const scoof::CString<> venue{"OKX"};
    };
}

TEST_F(OkxDataClientNetworkTest, QuotesAndTradesReachTheEngine) {
    const scoof::CString<> key("BTC-USDT-SWAP.OKX");
    ASSERT_TRUE(engine.execute(Engine::Subscribe{.type = Engine::DataType::of<QuoteTick>(), .key = key, .venue = venue}));
    ASSERT_TRUE(engine.execute(Engine::Subscribe{.type = Engine::DataType::of<TradeTick>(), .key = key, .venue = venue}));
    const auto& feed = client->feed();
    run_until([&] {
        return (engine.last<QuoteTick>(key.view()) != nullptr && engine.last<TradeTick>(key.view()) != nullptr)
            || (feed.stats().disconnects > 0 && feed.stats().messages == 0);
    });
    if (!feed.ready() || feed.stats().messages == 0) {
        GTEST_SKIP() << "OKX is not reachable from here";
    }

    const QuoteTick* quote = engine.last<QuoteTick>(key.view());
    ASSERT_NE(quote, nullptr) << "no quote";
    // At the instrument's precisions, its sizes in BTC: OKX's lot of contracts times 0.01 BTC.
    const auto& spec = scoof::spec_of(*instruments.find(key.view()));
    EXPECT_EQ(quote->bid().precision(), spec.price_precision());
    EXPECT_EQ(quote->bid_size().precision(), spec.size_precision());
    EXPECT_EQ(sizes.find("BTC-USDT-SWAP"), scoof::protocol::Decimal(1, 2));
    EXPECT_LT(quote->bid(), quote->ask());
    ASSERT_NE(engine.last<TradeTick>(key.view()), nullptr) << "no trade";
    EXPECT_EQ(feed.stats().unconvertible, 0u);
    EXPECT_EQ(feed.stats().rejected, 0u);
}

TEST_F(OkxDataClientNetworkTest, HistoryReachesTheEngine) {
    // More bars than OKX keeps among its recent candles: the older ones follow.
    std::vector<Bar> bars;
    std::size_t trades = 0;
    int answers = 0;
    ASSERT_TRUE(engine.request({.type = Engine::DataType::of<Bar>(), .key = scoof::CString<>("BTC-USDT-SWAP.OKX-1-MINUTE-LAST-EXTERNAL"), .limit = 2000, .venue = venue},
                               [&](Engine::RequestId, const std::span<const Engine::Data> data) {
                                   ++answers;
                                   for (const auto& item: data) {
                                       bars.push_back(std::get<Bar>(item));
                                   }
                               }));
    ASSERT_TRUE(engine.request({.type = Engine::DataType::of<TradeTick>(), .key = scoof::CString<>("BTC-USDT-SWAP.OKX"), .limit = 100, .venue = venue},
                               [&](Engine::RequestId, const std::span<const Engine::Data> data) {
                                   ++answers;
                                   trades = data.size();
                               }));
    run_until([&] { return answers == 2; });
    if (!client->feed().ready()) {
        GTEST_SKIP() << "OKX is not reachable from here";
    }
    ASSERT_EQ(answers, 2);
    ASSERT_EQ(bars.size(), 2000u);
    for (std::size_t i = 1; i < bars.size(); ++i) {
        ASSERT_EQ(bars[i].ts_venue() - bars[i - 1].ts_venue(), 1min) << "at " << i;
    }
    EXPECT_EQ(trades, 100u);
}

TEST(OkxMarketFeedNetworkTest, OrderBooksStayInSync) {
    const scoof::io::IOContext context;
    auto http = scoof::https::HttpsClient::create(context, {.host = std::string(api::REST_HOST)});
    ASSERT_TRUE(http) << http.error().message();
    scoof::Instruments instruments;
    scoof::Currencies currencies;
    scoof::adapter::okx::ContractSizes sizes;

    // A book kept from the deltas, as a subscriber keeps one: each applies.
    std::optional<scoof::OrderBook> book;
    std::size_t refused = 0;
    scoof::adapter::okx::MarketFeed feed(context, scoof::adapter::fetch_with(*http), instruments, currencies, sizes,
                                         scoof::adapter::okx::MarketFeedConfig{.inst_types = {api::InstType::Swap}},
                                         scoof::adapter::okx::MarketFeedCallbacks{.on_book = [&](const scoof::OrderBookDeltas& deltas) {
                                             if (!book) {
                                                 book.emplace(deltas.instrument_id(), deltas.price_precision(), deltas.size_precision());
                                             }
                                             refused += book->apply(deltas) ? 0 : 1;
                                         }});
    ASSERT_TRUE(feed.subscribe_book("BTC-USDT-SWAP.OKX"));
    feed.start();

    const auto deadline = std::chrono::steady_clock::now() + 60s;
    while (std::chrono::steady_clock::now() < deadline && feed.stats().books < 100) {
        static_cast<void>(context.poll());
        std::this_thread::sleep_for(1ms);
        if (feed.stats().disconnects > 0 && feed.stats().messages == 0) {
            break; // never got through
        }
    }
    if (!feed.ready() || feed.stats().messages == 0) {
        GTEST_SKIP() << "OKX is not reachable from here";
    }
    feed.stop();

    EXPECT_GE(feed.stats().books, 100u);
    EXPECT_EQ(feed.stats().book_resyncs, 0u);
    EXPECT_EQ(feed.stats().unconvertible, 0u);
    EXPECT_EQ(refused, 0u);
    ASSERT_TRUE(book);
    EXPECT_GT(book->levels(scoof::BookSide::Bid), 10u);
    EXPECT_GT(book->levels(scoof::BookSide::Ask), 10u);
    EXPECT_FALSE(book->crossed());
}

// A key of no instrument OKX lists, among good ones in one request: the good ones are served,
// the other dropped.
TEST(OkxMarketFeedNetworkTest, AChannelOkxHasNotIsDropped) {
    const scoof::io::IOContext context;
    auto http = scoof::https::HttpsClient::create(context, {.host = std::string(api::REST_HOST)});
    ASSERT_TRUE(http) << http.error().message();
    scoof::Instruments instruments;
    scoof::Currencies currencies;
    scoof::adapter::okx::ContractSizes sizes;

    std::size_t quotes = 0;
    std::vector<std::string> refused;
    scoof::adapter::okx::MarketFeed feed(context, scoof::adapter::fetch_with(*http), instruments, currencies, sizes,
                                         scoof::adapter::okx::MarketFeedConfig{.inst_types = {api::InstType::Swap}},
                                         scoof::adapter::okx::MarketFeedCallbacks{
                                             .on_quote = [&](const QuoteTick&) { ++quotes; },
                                             .on_refused = [&](const std::string_view topic) { refused.emplace_back(topic); },
                                         });
    ASSERT_TRUE(feed.subscribe_quotes("BTC-USDT-SWAP.OKX"));
    ASSERT_TRUE(feed.subscribe_quotes("NOSUCH-USDT-SWAP.OKX"));
    feed.start();

    const auto deadline = std::chrono::steady_clock::now() + 60s;
    while (std::chrono::steady_clock::now() < deadline && (quotes < 5 || refused.empty())) {
        static_cast<void>(context.poll());
        std::this_thread::sleep_for(1ms);
        if (feed.stats().disconnects > 0 && feed.stats().messages == 0) {
            break; // never got through
        }
    }
    if (!feed.ready() || feed.stats().messages == 0) {
        GTEST_SKIP() << "OKX is not reachable from here";
    }
    feed.stop();
    EXPECT_GE(quotes, 5u);
    EXPECT_EQ(refused, (std::vector<std::string>{"bbo-tbt:NOSUCH-USDT-SWAP"}));
    EXPECT_EQ(feed.stats().refused_topics, 1u);
}

// BTC-USDT-SWAP's funding rate, from "funding-rate", which OKX pushes on subscribing and then
// every 30 to 90 seconds, changed or not.
TEST(OkxMarketFeedNetworkTest, FundingRatesComeFromTheirChannel) {
    const scoof::io::IOContext context;
    auto http = scoof::https::HttpsClient::create(context, {.host = std::string(api::REST_HOST)});
    ASSERT_TRUE(http) << http.error().message();
    scoof::Instruments instruments;
    scoof::Currencies currencies;
    scoof::adapter::okx::ContractSizes sizes;

    std::vector<scoof::FundingRate> rates;
    scoof::adapter::okx::MarketFeed feed(context, scoof::adapter::fetch_with(*http), instruments, currencies, sizes,
                                         scoof::adapter::okx::MarketFeedConfig{.inst_types = {api::InstType::Swap}},
                                         scoof::adapter::okx::MarketFeedCallbacks{.on_funding = [&](const scoof::FundingRate& rate) { rates.push_back(rate); }});
    ASSERT_TRUE(feed.subscribe_funding("BTC-USDT-SWAP.OKX"));
    feed.start();

    const auto deadline = std::chrono::steady_clock::now() + 60s;
    while (std::chrono::steady_clock::now() < deadline && rates.empty()) {
        static_cast<void>(context.poll());
        std::this_thread::sleep_for(1ms);
        if (feed.stats().disconnects > 0 && feed.stats().messages == 0) {
            break; // never got through
        }
    }
    if (!feed.ready() || feed.stats().messages == 0) {
        GTEST_SKIP() << "OKX is not reachable from here";
    }
    feed.stop();

    ASSERT_FALSE(rates.empty()) << "no funding rate";
    const scoof::FundingRate& rate = rates.front();
    EXPECT_EQ(rate.instrument_id().value(), "BTC-USDT-SWAP.OKX");
    // OKX caps BTC-USDT-SWAP's rate well inside 1%; it is the current period's, charged at the
    // next funding time, within eight hours.
    const auto cap = rescale(scoof::Rate<>(1, 2), rate.rate().precision()); // 1%, at the rate's precision: Fixed<> compares only at one
    ASSERT_TRUE(cap);
    EXPECT_LT(scoof::abs(rate.rate()), *cap);
    EXPECT_GT(rate.funding_time(), rate.ts_venue());
    EXPECT_LE(rate.funding_time() - rate.ts_venue(), 8h);
    EXPECT_FALSE(rate.mark_price()); // OKX's channel has none
    EXPECT_EQ(feed.stats().unreadable, 0u);
    EXPECT_EQ(feed.stats().unconvertible, 0u);
    EXPECT_EQ(feed.stats().rejected, 0u);
}
