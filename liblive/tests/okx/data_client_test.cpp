#include <gtest/gtest.h>

#include <chrono>
#include <cstddef>
#include <format>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "engine/data/DataEngine.h"
#include "live/okx/OkxDataClient.h"
#include "protocol/okx/Endpoints.h"
#include "support/okx_test_data.h"

namespace {
    namespace api = scoof::okx;
    namespace data = scoof::adapter::okx::test;
    using scoof::Bar;
    using scoof::QuoteTick;
    using scoof::TradeTick;
    using scoof::adapter::FetchHandler;
    using scoof::adapter::okx::MarketFeedConfig;
    using scoof::https::HttpsResponse;
    using scoof::https::HttpsResult;
    using scoof::live::okx::OkxDataClient;
    using namespace std::chrono_literals;

    constexpr auto NOW = 42ms;
    constexpr std::string_view BARS = "BTC-USDT-SWAP.OKX-1-MINUTE-LAST-EXTERNAL";
    constexpr std::string_view SWAP = "BTC-USDT-SWAP";
    constexpr auto MINUTE = std::chrono::milliseconds(60'000);

    // `count` closed one-minute candles, newest first from `newest`, closing at 100.0 plus
    // their index from the newest.
    std::string candles(const std::chrono::milliseconds newest, const int count) {
        std::string list;
        for (int i = 0; i < count; ++i) {
            list += std::format(R"({}["{}","100.0","9999.0","99.0","{}.0","10","0.1","10","1"])", i == 0 ? "" : ",", (newest - i * MINUTE).count(), 100 + i);
        }
        return std::format(R"({{"code":"0","msg":"","data":[{}]}})", list);
    }

    HttpsResult ok(std::string body) {
        return HttpsResponse{.status = 200, .body = std::move(body)};
    }

    // An engine whose client is OKX's, its REST answers `responses`.
    class OkxDataClientTest: public testing::Test {
    protected:
        OkxDataClientTest() {
            responses[api::instruments_target(api::InstType::Swap)] = ok(std::string(data::SWAP_INSTRUMENTS));
        }

        scoof::adapter::RestFetch fetch() {
            return [this](const std::string target, FetchHandler handler) {
                const auto it = responses.find(target);
                handler(it != responses.end() ? it->second : ok("unexpected target " + target));
            };
        }

        static MarketFeedConfig config() {
            MarketFeedConfig out;
            out.inst_types = {api::InstType::Swap};
            out.clock = [] { return NOW; };
            return out;
        }

        std::map<std::string, HttpsResult> responses;
        scoof::io::IOContext context;
        scoof::Instruments instruments;
        scoof::Currencies currencies;
        scoof::adapter::okx::ContractSizes sizes;
    };
}

TEST_F(OkxDataClientTest, AnswersTheEnginesRequests) {
    using Engine = scoof::DataEngine<QuoteTick, TradeTick, Bar>;
    constexpr auto newest = 1'700'000'040'000ms;
    responses[api::candles_target(SWAP, "1m", std::nullopt, std::nullopt, 300)] = ok(candles(newest, 2));
    Engine::Bus bus;
    Engine engine(bus);
    ASSERT_TRUE(engine.register_client(
        std::make_unique<OkxDataClient<QuoteTick, TradeTick, Bar>>(context, fetch(), instruments, currencies, sizes, config())));
    ASSERT_TRUE(engine.start());

    std::vector<Engine::Data> bars;
    ASSERT_TRUE(engine.request({.type = Engine::DataType::of<Bar>(), .key = scoof::CString<>(BARS), .venue = scoof::CString<>("OKX")},
                               [&](Engine::RequestId, const std::span<const Engine::Data> data) { bars.assign(data.begin(), data.end()); }));
    ASSERT_EQ(bars.size(), 2u);
    EXPECT_EQ(std::get<Bar>(bars[0]).ts_venue(), newest);

    std::optional<std::size_t> quotes;
    ASSERT_TRUE(engine.request({.type = Engine::DataType::of<QuoteTick>(), .key = scoof::CString<>("BTC-USDT-SWAP.OKX"), .venue = scoof::CString<>("OKX")},
                               [&](Engine::RequestId, const std::span<const Engine::Data> data) { quotes = data.size(); }));
    EXPECT_EQ(quotes, 0u);
}
