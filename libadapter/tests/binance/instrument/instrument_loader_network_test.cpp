// Loads Binance's real list of USDⓈ-M contracts, so it needs internet access; `ctest -LE network`
// skips it. Binance blocks some regions (HTTP 451); the test is skipped there.

#include <gtest/gtest.h>

#include <cstdio>
#include <expected>
#include <optional>

#include "adapter/binance/instrument/InstrumentLoader.h"
#include "adapter/binance/protocol/Endpoints.h"
#include "connect/io/IOContext.h"

namespace {
    namespace api = scoof::binance;
    using scoof::adapter::InstrumentLoadErrc;
    using scoof::adapter::InstrumentLoadSummary;
    using scoof::adapter::binance::InstrumentLoadError;
    using namespace std::chrono_literals;
}

TEST(BinanceInstrumentLoaderNetworkTest, LoadsTheContracts) {
    const scoof::io::IOContext context;
    auto client = scoof::https::HttpsClient::create(context, {.host = std::string(api::MAINNET_REST_HOST)});
    ASSERT_TRUE(client) << client.error().message();

    scoof::Instruments instruments;
    scoof::Currencies currencies;
    scoof::adapter::binance::InstrumentLoader loader(scoof::adapter::fetch_with(*client), instruments, currencies);
    std::optional<std::expected<InstrumentLoadSummary, InstrumentLoadError>> outcome;
    loader.load([&](auto result) {
        outcome = std::move(result);
        context.stop();
    });
    const scoof::io::Timer deadline = context.after(60s, [&] { context.stop(); });
    context.run();

    ASSERT_TRUE(outcome) << "timed out";
    if (!*outcome && outcome->error().errc == InstrumentLoadErrc::http_error) {
        GTEST_SKIP() << "Binance is not reachable from here: " << outcome->error().detail;
    }
    ASSERT_TRUE(*outcome) << outcome->error().detail;
    std::printf("loaded %zu instruments, skipped %zu, %zu currencies\n", (*outcome)->loaded, (*outcome)->skipped, currencies.size());
    EXPECT_GT((*outcome)->loaded, 200u);
    const auto* btc = instruments.find_as<scoof::CryptoPerpetual>("BTCUSDT-LINEAR.BINANCE");
    ASSERT_NE(btc, nullptr);
    EXPECT_EQ(btc->settlement_currency().symbol(), "USDT");
    EXPECT_EQ(btc->contract_size(), scoof::Quantity(1, 0)); // sized in the base asset
}
