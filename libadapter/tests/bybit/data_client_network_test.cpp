// Runs BybitDataClient against Bybit itself: instruments over REST, quotes and trades over the
// public stream, into a DataEngine. Needs internet access; `ctest -LE network` skips it. Bybit
// blocks some regions; the test is skipped there.

#include <gtest/gtest.h>

#include <chrono>
#include <memory>
#include <thread>

#include "bybit/BybitDataClient.h"
#include "bybit/Endpoints.h"
#include "common/RestFetch.h"
#include "data/DataEngine.h"
#include "https/HttpsClient.h"
#include "io/IOContext.h"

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
    auto client = std::make_unique<scoof::adapter::bybit::BybitDataClient<QuoteTick, TradeTick, Bar>>(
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
