#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

#include "okx/parser/RestParser.h"

namespace {
    namespace okx = scoof::okx;
    using namespace std::chrono_literals;
    using okx::ParseErrc;
    using okx::ParseError;
    using scoof::protocol::Decimal;

    void expect_decimal(const Decimal value, const std::int64_t raw, const unsigned precision) {
        EXPECT_EQ(value.raw(), raw);
        EXPECT_EQ(value.precision(), precision);
    }

    void expect_decimal(const std::optional<Decimal>& value, const std::int64_t raw, const unsigned precision) {
        ASSERT_TRUE(value.has_value());
        expect_decimal(*value, raw, precision);
    }
}

class OkxRestParserTest: public testing::Test {
protected:
    std::vector<okx::InstrumentInfo> instruments(const std::string_view json) {
        auto response = parser.instruments(json);
        if (!response) {
            ADD_FAILURE() << to_string(response.error().errc) << " at '" << response.error().field << "'";
            return {};
        }
        EXPECT_TRUE(response->ok()) << response->msg;
        return std::move(response->data);
    }

    okx::RestParser parser;
};

TEST_F(OkxRestParserTest, Swap) {
    const auto list = instruments(R"({"code":"0","msg":"","data":[{"alias":"","baseCcy":"","category":"1","ctMult":"1",
        "ctType":"linear","ctVal":"0.01","ctValCcy":"BTC","expTime":"","instFamily":"BTC-USDT","instId":"BTC-USDT-SWAP",
        "instType":"SWAP","lever":"100","listTime":"1573557408000","lotSz":"0.1","maxIcebergSz":"100000000.0000000000000000",
        "maxLmtAmt":"20000000","maxLmtSz":"100000000","maxMktAmt":"","maxMktSz":"12000","maxStopSz":"12000",
        "maxTriggerSz":"100000000.0000000000000000","maxTwapSz":"100000000.0000000000000000","minSz":"0.1","optType":"",
        "quoteCcy":"","ruleType":"normal","settleCcy":"USDT","state":"live","stk":"","tickSz":"0.1","uly":"BTC-USDT"}]})");
    ASSERT_EQ(list.size(), 1u);
    const auto& swap = list[0];
    EXPECT_EQ(swap.inst_type, okx::InstType::Swap);
    EXPECT_EQ(swap.inst_id, "BTC-USDT-SWAP");
    EXPECT_EQ(swap.state, okx::InstrumentState::Live);
    EXPECT_EQ(swap.contract_type, okx::ContractType::Linear);
    EXPECT_EQ(swap.settle_ccy, "USDT");
    EXPECT_EQ(swap.underlying, "BTC-USDT");
    EXPECT_EQ(swap.base_ccy, "");
    expect_decimal(swap.contract_value, 1, 2);
    EXPECT_EQ(swap.contract_value_ccy, "BTC");
    expect_decimal(swap.tick_size, 1, 1);
    expect_decimal(swap.lot_size, 1, 1);
    expect_decimal(swap.min_size, 1, 1);
    expect_decimal(swap.max_leverage, 100, 0);
    expect_decimal(swap.max_market_size, 12000, 0);
    EXPECT_FALSE(swap.max_market_amount);
    EXPECT_EQ(swap.list_time, 1573557408000ms);
    EXPECT_FALSE(swap.expiry_time);
    EXPECT_FALSE(swap.option_type);
}

TEST_F(OkxRestParserTest, SpotAndOption) {
    const auto list = instruments(R"({"code":"0","msg":"","data":[
        {"baseCcy":"BTC","ctMult":"","ctType":"","ctVal":"","ctValCcy":"","expTime":"","instFamily":"","instId":"BTC-USDT",
         "instType":"SPOT","lever":"10","listTime":"1606468572000","lotSz":"0.00000001","maxLmtSz":"9999999999","maxMktSz":"1000000",
         "minSz":"0.00001","optType":"","quoteCcy":"USDT","settleCcy":"","state":"live","stk":"","tickSz":"0.1","uly":""},
        {"baseCcy":"","ctMult":"0.1","ctType":"","ctVal":"1","ctValCcy":"BTC","expTime":"1703836800000","instFamily":"BTC-USD",
         "instId":"BTC-USD-231229-80000-C","instType":"OPTION","lever":"","listTime":"1688630400000","lotSz":"1","minSz":"1",
         "optType":"C","quoteCcy":"","settleCcy":"BTC","state":"live","stk":"80000","tickSz":"0.0005","uly":"BTC-USD"}]})");
    ASSERT_EQ(list.size(), 2u);
    const auto& spot = list[0];
    EXPECT_EQ(spot.inst_type, okx::InstType::Spot);
    EXPECT_EQ(spot.base_ccy, "BTC");
    EXPECT_EQ(spot.quote_ccy, "USDT");
    EXPECT_FALSE(spot.contract_type);
    EXPECT_FALSE(spot.contract_value);
    expect_decimal(spot.lot_size, 1, 8);

    const auto& option = list[1];
    EXPECT_EQ(option.option_type, okx::OptionType::Call);
    expect_decimal(option.strike, 80000, 0);
    EXPECT_EQ(option.expiry_time, 1703836800000ms);
    expect_decimal(option.tick_size, 5, 4);
}

TEST_F(OkxRestParserTest, RejectionIsAResponseWithoutData) {
    const auto response = parser.instruments(R"({"code":"51000","msg":"Parameter instType error","data":[]})");
    ASSERT_TRUE(response);
    EXPECT_FALSE(response->ok());
    EXPECT_EQ(response->code, 51000);
    EXPECT_EQ(response->msg, "Parameter instType error");
    EXPECT_TRUE(response->data.empty());
}

TEST_F(OkxRestParserTest, InvalidResponsesAreNamed) {
    const auto error = [&](const std::string_view json) {
        const auto response = parser.instruments(json);
        EXPECT_FALSE(response) << "parsed";
        return response ? ParseError{} : response.error();
    };
    EXPECT_EQ(error("<html>502</html>"), (ParseError{ParseErrc::invalid_json, ""}));
    EXPECT_EQ(error(R"({"msg":""})"), (ParseError{ParseErrc::missing_field, "code"}));
    EXPECT_EQ(error(R"({"code":"0","msg":""})"), (ParseError{ParseErrc::missing_field, "data"}));
    EXPECT_EQ(error(R"({"code":"0","data":[{"instId":"X","instType":"SPOT","lotSz":"1","minSz":"1","state":"halted","tickSz":"1"}]})"),
              (ParseError{ParseErrc::invalid_field, "state"}));
}
