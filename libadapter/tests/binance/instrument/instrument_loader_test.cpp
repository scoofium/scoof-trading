#include <gtest/gtest.h>

#include <chrono>
#include <expected>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "adapter/binance/instrument/InstrumentLoader.h"
#include "adapter/common/instrument/InstrumentLoadErrc.h"
#include "support/binance_test_data.h"

namespace {
    using scoof::Currencies;
    using scoof::CryptoFuture;
    using scoof::CryptoPerpetual;
    using scoof::InstrumentId;
    using scoof::Instruments;
    using scoof::Money;
    using scoof::Price;
    using scoof::Quantity;
    using scoof::adapter::FetchHandler;
    using scoof::adapter::InstrumentLoadErrc;
    using scoof::adapter::InstrumentLoadSummary;
    using scoof::adapter::binance::InstrumentLoader;
    using scoof::adapter::binance::InstrumentLoadError;
    using scoof::adapter::test::BINANCE_EXCHANGE_INFO;
    using scoof::https::HttpsResponse;
    using scoof::https::HttpsResult;
    using namespace std::chrono_literals;

    using Outcome = std::expected<InstrumentLoadSummary, InstrumentLoadError>;

    class BinanceInstrumentLoaderTest: public testing::Test {
    protected:
        // Answers every request with `response`, recording its target.
        scoof::adapter::RestFetch fetch() {
            return [this](std::string target, FetchHandler handler) {
                targets.push_back(std::move(target));
                handler(response);
            };
        }

        Outcome load() {
            InstrumentLoader loader(fetch(), instruments, currencies);
            std::optional<Outcome> outcome;
            loader.load([&](Outcome result) { outcome = std::move(result); });
            EXPECT_TRUE(outcome);
            return std::move(*outcome);
        }

        HttpsResult response = HttpsResponse{.status = 200, .body = std::string(BINANCE_EXCHANGE_INFO)};
        std::vector<std::string> targets;
        Instruments instruments;
        Currencies currencies;
    };
}

TEST_F(BinanceInstrumentLoaderTest, LoadsEveryContractOfExchangeInfo) {
    const auto outcome = load();
    ASSERT_TRUE(outcome);
    EXPECT_EQ(outcome->loaded, 2u);
    EXPECT_EQ(outcome->skipped, 1u); // the one settling
    EXPECT_EQ(targets, std::vector<std::string>{"/fapi/v1/exchangeInfo"});

    const auto* perpetual = std::get_if<CryptoPerpetual>(instruments.find(*InstrumentId::from("BTCUSDT-LINEAR.BINANCE")));
    ASSERT_NE(perpetual, nullptr);
    EXPECT_EQ(perpetual->spec().price_increment(), Price(10, 2));
    EXPECT_EQ(perpetual->spec().size_increment(), Quantity(1, 3));
    EXPECT_EQ(perpetual->spec().max_quantity(), Quantity(1000, 0));
    EXPECT_EQ(perpetual->spec().max_market_quantity(), Quantity(120, 0));
    EXPECT_EQ(perpetual->spec().min_notional(), Money(100, 0));
    EXPECT_EQ(perpetual->base_currency().symbol(), "BTC");
    EXPECT_EQ(perpetual->settlement_currency().symbol(), "USDT");

    const auto* future = std::get_if<CryptoFuture>(instruments.find(*InstrumentId::from("BTCUSDT_261225-LINEAR.BINANCE")));
    ASSERT_NE(future, nullptr);
    EXPECT_EQ(future->activation(), 1790409600000ms);
    EXPECT_EQ(future->expiration(), 1798185600000ms);
    EXPECT_FALSE(future->spec().max_market_quantity());

    EXPECT_EQ(instruments.find(*InstrumentId::from("GONEUSDT-LINEAR.BINANCE")), nullptr);
}

TEST_F(BinanceInstrumentLoaderTest, ARefusalStopsTheLoad) {
    response = HttpsResponse{.status = 200, .body = R"({"code":-1003,"msg":"Too many requests."})"};
    const auto refused = load();
    ASSERT_FALSE(refused);
    EXPECT_EQ(refused.error().errc, InstrumentLoadErrc::rejected);
    EXPECT_EQ(refused.error().detail, "code -1003: Too many requests.");

    response = HttpsResponse{.status = 418, .body = "banned"};
    const auto banned = load();
    ASSERT_FALSE(banned);
    EXPECT_EQ(banned.error().errc, InstrumentLoadErrc::http_error);
}

TEST_F(BinanceInstrumentLoaderTest, ReadsASavedResponse) {
    InstrumentLoader loader({}, instruments, currencies);
    const auto read = loader.read_saved(BINANCE_EXCHANGE_INFO);
    ASSERT_TRUE(read);
    EXPECT_EQ(read->loaded, 2u);
    EXPECT_NE(instruments.find(*InstrumentId::from("BTCUSDT-LINEAR.BINANCE")), nullptr);

    const auto other = loader.read_saved(R"({"list":[]})");
    ASSERT_FALSE(other);
    EXPECT_EQ(other.error().errc, InstrumentLoadErrc::invalid_response);
}
