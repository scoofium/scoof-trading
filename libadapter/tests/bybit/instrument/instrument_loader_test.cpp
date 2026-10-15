#include <gtest/gtest.h>

#include <array>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "adapter/bybit/instrument/InstrumentLoader.h"
#include "adapter/common/instrument/InstrumentLoadErrc.h"

namespace {
    namespace api = scoof::bybit;
    using scoof::Currencies;
    using scoof::Currency;
    using scoof::CryptoPerpetual;
    using scoof::CurrencyPair;
    using scoof::Instruments;
    using scoof::adapter::FetchHandler;
    using scoof::adapter::InstrumentLoadErrc;
    using scoof::adapter::bybit::InstrumentLoadError;
    using scoof::adapter::InstrumentLoadSummary;
    using scoof::adapter::bybit::InstrumentLoader;
    using scoof::https::HttpsFailure;
    using scoof::https::HttpsResponse;
    using scoof::https::HttpsResult;

    using Outcome = std::expected<InstrumentLoadSummary, InstrumentLoadError>;

    // A linear perpetual as instruments-info lists it, with only what is read.
    std::string linear(const std::string& symbol, const std::string& base) {
        return R"({"symbol":")" + symbol + R"(","contractType":"LinearPerpetual","status":"Trading","baseCoin":")" + base
            + R"(","quoteCoin":"USDT","launchTime":"1585526400000","deliveryTime":"0","priceScale":"2",
            "priceFilter":{"minPrice":"0.10","maxPrice":"1999999.80","tickSize":"0.10"},
            "lotSizeFilter":{"maxOrderQty":"1190.000","minOrderQty":"0.001","qtyStep":"0.001","minNotionalValue":"5"},
            "settleCoin":"USDT"})";
    }

    std::string page(const std::string& category, const std::string& list, const std::string& cursor) {
        return R"({"retCode":0,"retMsg":"OK","result":{"category":")" + category + R"(","list":[)" + list
            + R"(],"nextPageCursor":")" + cursor + R"("},"retExtInfo":{},"time":1})";
    }

    HttpsResult ok(std::string body) {
        return HttpsResponse{.status = 200, .body = std::move(body)};
    }

    // Answers each target from `responses`, at once or, while `hold` is set, only when release()
    // is called; records the targets asked for.
    struct FakeFetch final {
        std::map<std::string, HttpsResult> responses;
        std::vector<std::string> targets;
        bool hold = false;
        std::vector<std::pair<std::string, FetchHandler>> held;

        scoof::adapter::RestFetch fetch() {
            return [this](std::string target, FetchHandler handler) {
                targets.push_back(target);
                if (hold) {
                    held.emplace_back(std::move(target), std::move(handler));
                    return;
                }
                answer(target, handler);
            };
        }

        void answer(const std::string& target, FetchHandler& handler) {
            const auto it = responses.find(target);
            handler(it != responses.end() ? it->second : ok("unexpected target " + target));
        }

        void release() {
            auto pending = std::move(held);
            held.clear();
            for (auto& [target, handler]: pending) {
                answer(target, handler);
            }
        }
    };

    class InstrumentLoaderTest: public testing::Test {
    protected:
        Outcome load(const std::vector<api::Category>& categories) {
            std::optional<Outcome> outcome;
            loader.load(categories, [&](Outcome result) { outcome = std::move(result); });
            EXPECT_TRUE(outcome) << "done not called";
            return outcome.value_or(std::unexpected(InstrumentLoadError{}));
        }

        FakeFetch fake;
        Instruments instruments;
        Currencies currencies;
        InstrumentLoader loader{fake.fetch(), instruments, currencies};
    };
}

TEST_F(InstrumentLoaderTest, LoadsEveryPageOfEachCategory) {
    fake.responses.emplace("/v5/market/instruments-info?category=linear&limit=1000",
        ok(page("linear", linear("BTCUSDT", "BTC") + "," + linear("ETHUSDT", "ETH"), "first%3DBTCUSDT")));
    fake.responses.emplace("/v5/market/instruments-info?category=linear&limit=1000&cursor=first%3DBTCUSDT",
        ok(page("linear", linear("SOLUSDT", "SOL"), "")));
    fake.responses.emplace("/v5/market/instruments-info?category=spot", ok(page("spot",
        R"({"symbol":"BTCUSDT","baseCoin":"BTC","quoteCoin":"USDT","status":"Trading",
            "lotSizeFilter":{"basePrecision":"0.000001","minOrderQty":"0.000048","maxOrderQty":"71.73956243","minOrderAmt":"1","maxOrderAmt":"2000000"},
            "priceFilter":{"tickSize":"0.01"}})", "")));

    const auto outcome = load({api::Category::Linear, api::Category::Spot});
    ASSERT_TRUE(outcome) << outcome.error().detail;
    EXPECT_EQ(outcome->loaded, 4u);
    EXPECT_EQ(outcome->skipped, 0u);
    EXPECT_EQ(fake.targets.size(), 3u);
    EXPECT_FALSE(loader.loading());

    EXPECT_NE(instruments.find_as<CryptoPerpetual>("SOLUSDT-LINEAR.BYBIT"), nullptr);
    EXPECT_NE(instruments.find_as<CurrencyPair>("BTCUSDT-SPOT.BYBIT"), nullptr);
    EXPECT_NE(instruments.find_as<CryptoPerpetual>("BTCUSDT-LINEAR.BYBIT"), nullptr);
}

TEST_F(InstrumentLoaderTest, AddsUnknownCurrenciesAndKeepsKnownOnes) {
    currencies.add(*Currency::from(2, "USDT"));
    fake.responses.emplace("/v5/market/instruments-info?category=linear&limit=1000", ok(page("linear", linear("BTCUSDT", "BTC"), "")));

    ASSERT_TRUE(load({api::Category::Linear}));
    ASSERT_NE(currencies.find("BTC"), nullptr);
    EXPECT_EQ(currencies.find("BTC")->precision(), 8);  // the default for a currency first met
    EXPECT_EQ(currencies.find("USDT")->precision(), 2); // as it was known
    const auto* perpetual = instruments.find_as<CryptoPerpetual>("BTCUSDT-LINEAR.BYBIT");
    ASSERT_NE(perpetual, nullptr);
    EXPECT_EQ(perpetual->quote_currency().precision(), 2);
}

TEST_F(InstrumentLoaderTest, CountsWhatItSkips) {
    std::string closed = linear("OLDUSDT", "OLD");
    closed.replace(closed.find("\"Trading\""), 9, "\"Closed\"");
    fake.responses.emplace("/v5/market/instruments-info?category=linear&limit=1000", ok(page("linear", linear("BTCUSDT", "BTC") + "," + closed, "")));

    const auto outcome = load({api::Category::Linear});
    ASSERT_TRUE(outcome);
    EXPECT_EQ(outcome->loaded, 1u);
    EXPECT_EQ(outcome->skipped, 1u);
    EXPECT_EQ(instruments.find("OLDUSDT-LINEAR.BYBIT"), nullptr);
}

TEST_F(InstrumentLoaderTest, StopsAtTheFirstFailureKeepingWhatItLoaded) {
    fake.responses.emplace("/v5/market/instruments-info?category=linear&limit=1000", ok(page("linear", linear("BTCUSDT", "BTC"), "")));
    fake.responses.emplace("/v5/market/instruments-info?category=inverse&limit=1000", HttpsResponse{.status = 403, .body = "blocked"});

    const auto outcome = load({api::Category::Linear, api::Category::Inverse, api::Category::Spot});
    ASSERT_FALSE(outcome);
    EXPECT_EQ(outcome.error().errc, InstrumentLoadErrc::http_error);
    EXPECT_EQ(outcome.error().category, api::Category::Inverse);
    EXPECT_EQ(outcome.error().detail, "HTTP 403: blocked");
    EXPECT_EQ(instruments.size(), 1u); // linear's, kept
    EXPECT_EQ(fake.targets.size(), 2u); // spot never asked for
}

TEST_F(InstrumentLoaderTest, ReportsEachKindOfFailure) {
    const std::string target = "/v5/market/instruments-info?category=linear&limit=1000";

    fake.responses.insert_or_assign(target, std::unexpected(HttpsFailure{.error = scoof::https::errc::timeout}));
    EXPECT_EQ(load({api::Category::Linear}).error().errc, InstrumentLoadErrc::request_failed);

    fake.responses.insert_or_assign(target, ok("<html>"));
    EXPECT_EQ(load({api::Category::Linear}).error().errc, InstrumentLoadErrc::invalid_response);

    fake.responses.insert_or_assign(target, ok(R"({"retCode":10001,"retMsg":"params error","result":{},"time":1})"));
    const auto rejected = load({api::Category::Linear});
    EXPECT_EQ(rejected.error().errc, InstrumentLoadErrc::rejected);
    EXPECT_EQ(rejected.error().detail, "retCode 10001: params error");
}

TEST_F(InstrumentLoaderTest, DestroyedLoaderNeverCallsBack) {
    fake.hold = true;
    fake.responses.emplace("/v5/market/instruments-info?category=linear&limit=1000", ok(page("linear", linear("BTCUSDT", "BTC"), "")));
    bool called = false;
    {
        InstrumentLoader short_lived(fake.fetch(), instruments, currencies);
        short_lived.load(std::array{api::Category::Linear}, [&](Outcome) { called = true; });
        EXPECT_TRUE(short_lived.loading());
    }
    fake.release(); // the response arrives after the loader is gone
    EXPECT_FALSE(called);
    EXPECT_TRUE(instruments.empty());
}

TEST_F(InstrumentLoaderTest, DoneMayStartAnotherLoad) {
    fake.responses.emplace("/v5/market/instruments-info?category=linear&limit=1000", ok(page("linear", linear("BTCUSDT", "BTC"), "")));
    fake.responses.emplace("/v5/market/instruments-info?category=spot", ok(page("spot", "", "")));
    std::optional<Outcome> second;
    loader.load(std::array{api::Category::Linear}, [&](Outcome) {
        loader.load(std::array{api::Category::Spot}, [&](Outcome outcome) { second = std::move(outcome); });
    });
    ASSERT_TRUE(second);
    EXPECT_TRUE(*second);
    EXPECT_FALSE(loader.loading());
}

TEST_F(InstrumentLoaderTest, NothingToLoadIsDoneAtOnce) {
    const auto outcome = load({});
    ASSERT_TRUE(outcome);
    EXPECT_EQ(outcome->loaded, 0u);
    EXPECT_TRUE(fake.targets.empty());
}

TEST_F(InstrumentLoaderTest, ReadsSavedResponsesWithoutFetching) {
    // The first page's cursor names a page not saved: every page given is read, and no other asked for.
    const std::string first = page("linear", linear("BTCUSDT", "BTC") + "," + linear("ETHUSDT", "ETH"), "first%3DBTCUSDT");
    const std::string second = page("linear", linear("SOLUSDT", "SOL"), "");
    const std::array<std::string_view, 2> pages{first, second};

    const auto summary = loader.read_saved(api::Category::Linear, pages);
    ASSERT_TRUE(summary) << summary.error().detail;
    EXPECT_EQ(summary->loaded, 3u);
    EXPECT_TRUE(fake.targets.empty());
    EXPECT_NE(instruments.find_as<CryptoPerpetual>("SOLUSDT-LINEAR.BYBIT"), nullptr);
    EXPECT_NE(currencies.find("SOL"), nullptr);
}

TEST_F(InstrumentLoaderTest, ASavedResponseThatIsNoInstrumentListIsRefused) {
    const std::string good = page("linear", linear("BTCUSDT", "BTC"), "");
    const std::array<std::string_view, 2> pages{good, "<html>blocked</html>"};
    const auto refused = loader.read_saved(api::Category::Linear, pages);
    ASSERT_FALSE(refused);
    EXPECT_EQ(refused.error().errc, InstrumentLoadErrc::invalid_response);
    EXPECT_EQ(refused.error().response, 1u); // the second of those given
    EXPECT_NE(instruments.find("BTCUSDT-LINEAR.BYBIT"), nullptr); // what was read until then is kept

    const std::array<std::string_view, 1> rejected{R"({"retCode":10001,"retMsg":"params error","result":{},"retExtInfo":{},"time":1})"};
    const auto error = loader.read_saved(api::Category::Linear, rejected);
    ASSERT_FALSE(error);
    EXPECT_EQ(error.error().errc, InstrumentLoadErrc::rejected);
    EXPECT_NE(error.error().detail.find("params error"), std::string::npos);
}

TEST(InstrumentLoadErrcTest, NamesEachError) {
    EXPECT_EQ(to_string(InstrumentLoadErrc::request_failed), "request failed");
    EXPECT_EQ(to_string(InstrumentLoadErrc::invalid_response), "invalid response");
    EXPECT_EQ(to_string(InstrumentLoadErrc::rejected), "rejected");
}
