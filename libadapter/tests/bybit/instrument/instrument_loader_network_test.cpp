// Loads Bybit's real instrument lists, so it needs internet access; `ctest -LE network` skips
// it. Bybit blocks some regions (HTTP 403); the test is skipped there.

#include <gtest/gtest.h>

#include <array>
#include <cstdio>
#include <expected>
#include <optional>

#include "adapter/bybit/instrument/InstrumentLoader.h"
#include "io/IOContext.h"
#include "protocol/bybit/Endpoints.h"

namespace {
    namespace api = scoof::bybit;
    using scoof::adapter::InstrumentLoadErrc;
    using scoof::adapter::bybit::InstrumentLoadError;
    using scoof::adapter::InstrumentLoadSummary;
    using namespace std::chrono_literals;
}

TEST(BybitInstrumentLoaderNetworkTest, LoadsLinearInverseAndSpot) {
    const scoof::io::IOContext context;
    auto client = scoof::https::HttpsClient::create(context, {.host = std::string(api::MAINNET_REST_HOST)});
    ASSERT_TRUE(client) << client.error().message();

    scoof::Instruments instruments;
    scoof::Currencies currencies;
    scoof::adapter::bybit::InstrumentLoader loader(scoof::adapter::fetch_with(*client), instruments, currencies);
    std::optional<std::expected<InstrumentLoadSummary, InstrumentLoadError>> outcome;
    loader.load(std::array{api::Category::Linear, api::Category::Inverse, api::Category::Spot}, [&](auto result) {
        outcome = std::move(result);
        context.stop();
    });
    const scoof::io::Timer deadline = context.after(60s, [&] { context.stop(); });
    context.run();

    ASSERT_TRUE(outcome) << "timed out";
    if (!*outcome && outcome->error().errc == InstrumentLoadErrc::http_error) {
        GTEST_SKIP() << "Bybit is not reachable from here: " << outcome->error().detail;
    }
    ASSERT_TRUE(*outcome) << outcome->error().detail;
    std::printf("loaded %zu instruments, skipped %zu, %zu currencies\n", (*outcome)->loaded, (*outcome)->skipped, currencies.size());
    EXPECT_GT((*outcome)->loaded, 200u);
    // Nothing listed as trading should be rejected by the model.
    EXPECT_LT((*outcome)->skipped, (*outcome)->loaded / 100);
    const auto* btc = instruments.find_as<scoof::CryptoPerpetual>("BTCUSDT-LINEAR.BYBIT");
    ASSERT_NE(btc, nullptr);
    EXPECT_EQ(btc->settlement_currency().symbol(), "USDT");
    EXPECT_NE(instruments.find_as<scoof::CurrencyPair>("BTCUSDT-SPOT.BYBIT"), nullptr);
    const auto* inverse = instruments.find_as<scoof::CryptoPerpetual>("BTCUSD-INVERSE.BYBIT");
    ASSERT_NE(inverse, nullptr);
    EXPECT_TRUE(inverse->inverse());
    EXPECT_EQ(inverse->settlement_currency().symbol(), "BTC");
}
