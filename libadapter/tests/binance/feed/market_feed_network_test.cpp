// Runs the market feed against Binance's real streams and REST API, of mainnet and of the
// testnet, so it needs internet access; `ctest -LE network` skips it. Binance blocks some
// regions; the test is skipped there.

#include <gtest/gtest.h>

#include <chrono>
#include <optional>
#include <string>
#include <vector>

#include "adapter/binance/Environment.h"
#include "adapter/binance/feed/MarketFeed.h"
#include "connect/io/IOContext.h"

namespace {
    using scoof::adapter::Environment;
    using scoof::adapter::binance::InstrumentLoadError;
    using scoof::adapter::binance::MarketFeed;
    using namespace std::chrono_literals;

    void receives_every_kind(const Environment environment) {
        const scoof::io::IOContext context;
        auto client = scoof::https::HttpsClient::create(context, {.host = std::string(scoof::adapter::binance::rest_host(environment))});
        ASSERT_TRUE(client) << client.error().message();

        std::optional<InstrumentLoadError> load_error;
        std::size_t quotes = 0;
        std::size_t trades = 0;
        std::size_t funding = 0;
        std::vector<scoof::OrderBookDeltas> books;
        const auto done = [&] { return quotes > 0 && trades > 0 && funding > 0 && books.size() >= 2; };
        const auto check = [&] {
            if (done()) {
                context.stop();
            }
        };

        scoof::Instruments instruments;
        scoof::Currencies currencies;
        MarketFeed feed(context, scoof::adapter::fetch_with(*client), instruments, currencies, {.environment = environment}, {
            .on_quote = [&](const scoof::QuoteTick&) { ++quotes; check(); },
            .on_trade = [&](const scoof::TradeTick&) { ++trades; check(); },
            .on_book = [&](const scoof::OrderBookDeltas& deltas) { books.push_back(deltas); check(); },
            .on_funding = [&](const scoof::FundingRate&) { ++funding; check(); },
            .on_instrument_error = [&](const InstrumentLoadError& error) {
                load_error = error;
                context.stop();
            },
        });
        ASSERT_TRUE(feed.subscribe_quotes("BTCUSDT-LINEAR.BINANCE"));
        ASSERT_TRUE(feed.subscribe_trades("BTCUSDT-LINEAR.BINANCE"));
        ASSERT_TRUE(feed.subscribe_book("BTCUSDT-LINEAR.BINANCE"));
        ASSERT_TRUE(feed.subscribe_funding("BTCUSDT-LINEAR.BINANCE"));
        feed.start();
        const scoof::io::Timer deadline = context.after(45s, [&] { context.stop(); });
        context.run();

        if (load_error && load_error->errc == scoof::adapter::InstrumentLoadErrc::http_error) {
            GTEST_SKIP() << "Binance is not reachable from here: " << load_error->detail;
        }
        ASSERT_FALSE(load_error) << load_error->detail;
        const auto& stats = feed.stats();
        EXPECT_GT(quotes, 0u);
        EXPECT_GT(trades, 0u);
        EXPECT_GT(funding, 0u);
        ASSERT_GE(books.size(), 2u) << "resyncs " << stats.book_resyncs;
        EXPECT_TRUE(books.front().is_snapshot());
        EXPECT_FALSE(books.back().is_snapshot());
        EXPECT_GT(books.back().sequence(), books.front().sequence());
        EXPECT_EQ(stats.unreadable, 0u);
        EXPECT_EQ(stats.unconvertible, 0u);
        EXPECT_EQ(stats.rejected, 0u);
    }
}

TEST(BinanceMarketFeedNetworkTest, ReceivesEveryKindOnMainnet) {
    receives_every_kind(Environment::mainnet);
}

TEST(BinanceMarketFeedNetworkTest, ReceivesEveryKindOnTheTestnet) {
    receives_every_kind(Environment::testnet);
}
