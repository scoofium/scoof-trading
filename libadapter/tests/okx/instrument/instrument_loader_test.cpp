#include <gtest/gtest.h>

#include <array>
#include <expected>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "adapter/okx/instrument/ContractSizing.h"
#include "adapter/okx/instrument/InstrumentLoader.h"
#include "adapter/okx/instrument/Symbology.h"
#include "protocol/okx/Endpoints.h"
#include "support/okx_test_data.h"

namespace {
    namespace api = scoof::okx;
    namespace data = scoof::adapter::okx::test;
    using scoof::Price;
    using scoof::Quantity;
    using scoof::adapter::FetchHandler;
    using scoof::adapter::InstrumentLoadErrc;
    using scoof::adapter::InstrumentLoadSummary;
    using scoof::adapter::okx::contracts_of;
    using scoof::adapter::okx::InstrumentLoadError;
    using scoof::adapter::okx::InstrumentLoader;
    using scoof::adapter::okx::quantity_of;
    using scoof::https::HttpsResponse;
    using scoof::https::HttpsResult;
    using namespace std::chrono_literals;

    using Outcome = std::expected<InstrumentLoadSummary, InstrumentLoadError>;

    HttpsResult ok(const std::string_view body) {
        return HttpsResponse{.status = 200, .body = std::string(body)};
    }

    class OkxInstrumentLoaderTest: public testing::Test {
    protected:
        OkxInstrumentLoaderTest() {
            responses[api::instruments_target(api::InstType::Spot)] = ok(data::SPOT_INSTRUMENTS);
            responses[api::instruments_target(api::InstType::Swap)] = ok(data::SWAP_INSTRUMENTS);
            responses[api::instruments_target(api::InstType::Futures)] = ok(data::FUTURES_INSTRUMENTS);
            responses[api::instruments_target(api::InstType::Option)] = ok(data::OPTION_INSTRUMENTS);
        }

        Outcome load(const std::vector<api::InstType>& types) {
            std::optional<Outcome> outcome;
            loader.load(types, [&](Outcome result) { outcome = std::move(result); });
            EXPECT_TRUE(outcome) << "not answered at once";
            return outcome.value_or(std::unexpected(InstrumentLoadError{}));
        }

        template<typename T>
        const T& find(const std::string_view id) {
            const T* found = instruments.find_as<T>(id);
            EXPECT_NE(found, nullptr) << id;
            return *found;
        }

        std::map<std::string, HttpsResult> responses;
        std::vector<std::string> targets;
        scoof::Instruments instruments;
        scoof::Currencies currencies;
        InstrumentLoader loader{[this](std::string target, FetchHandler handler) {
                                    targets.push_back(target);
                                    const auto it = responses.find(target);
                                    handler(it != responses.end() ? it->second : ok("unexpected " + target));
                                },
                                instruments, currencies};
    };
}

TEST_F(OkxInstrumentLoaderTest, LoadsEachTypeIntoTheRegistries) {
    const auto outcome = load({api::InstType::Spot, api::InstType::Swap, api::InstType::Futures, api::InstType::Option});
    ASSERT_TRUE(outcome);
    EXPECT_EQ(outcome->loaded, 3u);
    EXPECT_EQ(outcome->skipped, 3u); // the test instrument, the inverse swap and the option
    EXPECT_EQ(targets.size(), 4u);
    EXPECT_EQ(instruments.size(), 3u);
    EXPECT_NE(currencies.find("BTC"), nullptr);
    EXPECT_NE(currencies.find("USDT"), nullptr);
    EXPECT_NE(currencies.find("USD"), nullptr);
}

TEST_F(OkxInstrumentLoaderTest, SpotIsAPair) {
    ASSERT_TRUE(load({api::InstType::Spot}));
    const auto& pair = find<scoof::CurrencyPair>("BTC-USDT.OKX");
    EXPECT_EQ(pair.base_currency().symbol(), "BTC");
    EXPECT_EQ(pair.quote_currency().symbol(), "USDT");
    EXPECT_EQ(pair.spec().price_increment(), Price<>(1, 1));
    EXPECT_EQ(pair.spec().size_increment(), Quantity<>(1, 8));
    EXPECT_EQ(pair.spec().min_quantity(), Quantity<>(1, 5));
    EXPECT_FALSE(pair.spec().max_market_quantity()) << "a pair's maxMktSz is in the quote currency";
    EXPECT_FALSE(scoof::contract_size_of(*instruments.find("BTC-USDT.OKX")));
}

TEST_F(OkxInstrumentLoaderTest, LinearContractsAreSizedInTheBaseCurrency) {
    ASSERT_TRUE(load({api::InstType::Swap}));
    const auto& swap = find<scoof::CryptoPerpetual>("BTC-USDT-SWAP.OKX");
    EXPECT_EQ(swap.base_currency().symbol(), "BTC");
    EXPECT_EQ(swap.quote_currency().symbol(), "USDT");
    EXPECT_EQ(swap.settlement_currency().symbol(), "USDT");
    // 0.1 contracts of 0.01 BTC.
    EXPECT_EQ(swap.spec().size_increment(), Quantity<>(1, 3));
    EXPECT_EQ(swap.spec().min_quantity(), Quantity<>(1, 3));
    EXPECT_EQ(swap.spec().max_quantity(), Quantity<>(100000000, 2)); // 1e8 contracts, 1e6 BTC
    EXPECT_EQ(swap.spec().max_market_quantity(), Quantity<>(12000, 2)); // 12000 contracts, 120 BTC
    EXPECT_EQ(swap.contract_size(), Quantity<>(1, 2));
    const scoof::Instrument& instrument = *instruments.find("BTC-USDT-SWAP.OKX");
    EXPECT_EQ(quantity_of(instrument, scoof::protocol::Decimal(25, 1)), Quantity<>(25, 3)); // 2.5 contracts
    EXPECT_FALSE(quantity_of(instrument, scoof::protocol::Decimal(25, 2))) << "finer than a lot";
    EXPECT_EQ(contracts_of(instrument, Quantity<>(15, 3)), scoof::protocol::Decimal(15, 1));
}

TEST_F(OkxInstrumentLoaderTest, InverseContractsAreSkipped) {
    const auto outcome = load({api::InstType::Swap});
    ASSERT_TRUE(outcome);
    EXPECT_EQ(outcome->skipped, 1u);
    EXPECT_EQ(instruments.find("BTC-USD-SWAP.OKX"), nullptr);
}

TEST_F(OkxInstrumentLoaderTest, FuturesExpire) {
    ASSERT_TRUE(load({api::InstType::Futures}));
    const auto& future = find<scoof::CryptoFuture>("BTC-USDT-250328.OKX");
    EXPECT_EQ(future.activation(), 1727424000000ms);
    EXPECT_EQ(future.expiration(), 1743148800000ms);
    EXPECT_EQ(future.spec().size_increment(), Quantity<>(1, 3));
    EXPECT_EQ(future.contract_size(), Quantity<>(1, 2));
}

TEST_F(OkxInstrumentLoaderTest, FailuresSayWhereAndWhy) {
    responses[api::instruments_target(api::InstType::Swap)] = HttpsResponse{.status = 403, .body = "blocked"};
    auto outcome = load({api::InstType::Spot, api::InstType::Swap, api::InstType::Futures});
    ASSERT_FALSE(outcome);
    EXPECT_EQ(outcome.error().errc, InstrumentLoadErrc::http_error);
    EXPECT_EQ(outcome.error().inst_type, api::InstType::Swap);
    EXPECT_EQ(instruments.size(), 1u); // the spot loaded before stays
    EXPECT_EQ(targets.size(), 2u);

    responses[api::instruments_target(api::InstType::Swap)] = ok(R"({"code":"51000","msg":"Parameter instType error","data":[]})");
    outcome = load({api::InstType::Swap});
    ASSERT_FALSE(outcome);
    EXPECT_EQ(outcome.error().errc, InstrumentLoadErrc::rejected);
    EXPECT_EQ(outcome.error().detail, "code 51000: Parameter instType error");

    responses[api::instruments_target(api::InstType::Swap)] = ok("not json");
    EXPECT_EQ(load({api::InstType::Swap}).error().errc, InstrumentLoadErrc::invalid_response);
}

TEST_F(OkxInstrumentLoaderTest, ReadsSavedResponsesWithoutFetching) {
    const std::array lists{data::SPOT_INSTRUMENTS, data::SWAP_INSTRUMENTS};
    const auto summary = loader.read_saved(lists);
    ASSERT_TRUE(summary) << summary.error().detail;
    EXPECT_EQ(summary->loaded, 2u); // the pair and the linear swap
    EXPECT_TRUE(targets.empty());
    EXPECT_NE(instruments.find("BTC-USDT.OKX"), nullptr);
    // A linear swap is sized in its base currency, as when loaded from OKX: a tenth of a 0.01 BTC contract.
    EXPECT_EQ(find<scoof::CryptoPerpetual>("BTC-USDT-SWAP.OKX").spec().size_increment(), Quantity<>(1, 3));
    EXPECT_EQ(find<scoof::CryptoPerpetual>("BTC-USDT-SWAP.OKX").contract_size(), Quantity<>(1, 2));

    const std::array<std::string_view, 1> rejected{R"({"code":"51000","msg":"Parameter instType error","data":[]})"};
    const auto refused = loader.read_saved(rejected);
    ASSERT_FALSE(refused);
    EXPECT_EQ(refused.error().errc, InstrumentLoadErrc::rejected);
    EXPECT_NE(refused.error().detail.find("Parameter instType error"), std::string::npos);
}
