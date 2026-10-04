#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "bybit/parser/RestParser.h"

namespace {
    namespace bybit = scoof::bybit;
    using namespace std::chrono_literals;
    using bybit::ParseErrc;
    using bybit::ParseError;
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

class BybitRestParserTest: public testing::Test {
protected:
    // `json` read as an instruments page, failing the test if it is not one Bybit accepted.
    bybit::InstrumentsPage instruments(const std::string_view json) {
        auto response = parser.instruments(json);
        if (!response) {
            ADD_FAILURE() << to_string(response.error().errc) << " at '" << response.error().field << "'";
            return {};
        }
        EXPECT_TRUE(response->ok()) << response->ret_msg;
        return std::move(response->result);
    }

    ParseError error(const std::string_view json) {
        const auto response = parser.instruments(json);
        EXPECT_FALSE(response) << "parsed";
        return response ? ParseError{} : response.error();
    }

    bybit::RestParser parser;
};

TEST_F(BybitRestParserTest, LinearPerpetual) {
    const auto page = instruments(R"({"retCode":0,"retMsg":"OK","result":{"category":"linear","list":[{
        "symbol":"BTCUSDT","contractType":"LinearPerpetual","status":"Trading","baseCoin":"BTC","quoteCoin":"USDT",
        "launchTime":"1585526400000","deliveryTime":"0","deliveryFeeRate":"","priceScale":"2",
        "leverageFilter":{"minLeverage":"1","maxLeverage":"100.00","leverageStep":"0.01"},
        "priceFilter":{"minPrice":"0.10","maxPrice":"1999999.80","tickSize":"0.10"},
        "lotSizeFilter":{"maxOrderQty":"1190.000","minOrderQty":"0.001","qtyStep":"0.001","postOnlyMaxOrderQty":"1190.000",
                         "maxMktOrderQty":"500.000","minNotionalValue":"5"},
        "unifiedMarginTrade":true,"fundingInterval":480,"settleCoin":"USDT","copyTrading":"both",
        "upperFundingRate":"0.00375","lowerFundingRate":"-0.00375","isPreListing":false,"preListingInfo":null,
        "riskParameters":{"priceLimitRatioX":"0.01","priceLimitRatioY":"0.02"},"displayName":""}],
        "nextPageCursor":"first%3DBTCUSDT%26last%3DBTCUSDT"},"retExtInfo":{},"time":1735809771618})");
    EXPECT_EQ(page.category, bybit::Category::Linear);
    EXPECT_EQ(page.next_page_cursor, "first%3DBTCUSDT%26last%3DBTCUSDT");
    ASSERT_EQ(page.instruments.size(), 1u);

    const auto& btc = page.instruments[0];
    EXPECT_EQ(btc.symbol, "BTCUSDT");
    EXPECT_EQ(btc.contract_type, bybit::ContractType::LinearPerpetual);
    EXPECT_FALSE(btc.option_type);
    EXPECT_EQ(btc.status, bybit::InstrumentStatus::Trading);
    EXPECT_EQ(btc.base_coin, "BTC");
    EXPECT_EQ(btc.quote_coin, "USDT");
    EXPECT_EQ(btc.settle_coin, "USDT");
    EXPECT_EQ(btc.launch_time, 1585526400000ms);
    EXPECT_FALSE(btc.delivery_time); // "0": perpetual
    EXPECT_FALSE(btc.delivery_fee_rate); // ""
    EXPECT_EQ(btc.price_scale, 2);

    expect_decimal(btc.tick_size, 10, 2);
    expect_decimal(btc.min_price, 10, 2);
    expect_decimal(btc.max_price, 199999980, 2);

    expect_decimal(btc.qty_step, 1, 3);
    expect_decimal(btc.min_order_qty, 1, 3);
    expect_decimal(btc.max_order_qty, 1190000, 3);
    expect_decimal(btc.max_market_order_qty, 500000, 3);
    expect_decimal(btc.min_notional, 5, 0);
    EXPECT_FALSE(btc.max_notional);

    expect_decimal(btc.min_leverage, 1, 0);
    expect_decimal(btc.max_leverage, 10000, 2);
    expect_decimal(btc.leverage_step, 1, 2);

    EXPECT_EQ(btc.funding_interval, 480min);
    expect_decimal(btc.upper_funding_rate, 375, 5);
    expect_decimal(btc.lower_funding_rate, -375, 5);
}

TEST_F(BybitRestParserTest, InverseFutureHasADeliveryTime) {
    const auto page = instruments(R"({"retCode":0,"retMsg":"OK","result":{"category":"inverse","list":[{
        "symbol":"BTCUSDH25","contractType":"InverseFutures","status":"Trading","baseCoin":"BTC","quoteCoin":"USD",
        "launchTime":"1724227200000","deliveryTime":"1743148800000","deliveryFeeRate":"0.0005","priceScale":"1",
        "leverageFilter":{"minLeverage":"1","maxLeverage":"100.00","leverageStep":"0.01"},
        "priceFilter":{"minPrice":"0.5","maxPrice":"1999999.0","tickSize":"0.5"},
        "lotSizeFilter":{"maxOrderQty":"10000000","minOrderQty":"1","qtyStep":"1","postOnlyMaxOrderQty":"10000000","maxMktOrderQty":"2000000"},
        "unifiedMarginTrade":false,"fundingInterval":0,"settleCoin":"BTC"}],"nextPageCursor":""},"retExtInfo":{},"time":1})");
    ASSERT_EQ(page.instruments.size(), 1u);
    const auto& future = page.instruments[0];
    EXPECT_EQ(page.category, bybit::Category::Inverse);
    EXPECT_EQ(page.next_page_cursor, "");
    EXPECT_EQ(future.contract_type, bybit::ContractType::InverseFutures);
    EXPECT_EQ(future.delivery_time, 1743148800000ms);
    expect_decimal(future.delivery_fee_rate, 5, 4);
    expect_decimal(future.qty_step, 1, 0);
    EXPECT_FALSE(future.min_notional);
}

TEST_F(BybitRestParserTest, SpotNamesItsStepAndOrderValuesDifferently) {
    const auto page = instruments(R"({"retCode":0,"retMsg":"OK","result":{"category":"spot","list":[{
        "symbol":"BTCUSDT","baseCoin":"BTC","quoteCoin":"USDT","innovation":"0","status":"Trading","marginTrading":"utaOnly",
        "stTag":"0","lotSizeFilter":{"basePrecision":"0.000001","quotePrecision":"0.00000001","minOrderQty":"0.000048",
        "maxOrderQty":"71.73956243","minOrderAmt":"1","maxOrderAmt":"2000000"},"priceFilter":{"tickSize":"0.01"},
        "riskParameters":{"priceLimitRatioX":"0.01","priceLimitRatioY":"0.02"}}]},"retExtInfo":{},"time":1672712468011})");
    EXPECT_EQ(page.category, bybit::Category::Spot);
    EXPECT_EQ(page.next_page_cursor, ""); // spot does not page
    ASSERT_EQ(page.instruments.size(), 1u);

    const auto& spot = page.instruments[0];
    EXPECT_FALSE(spot.contract_type);
    EXPECT_EQ(spot.settle_coin, "");
    expect_decimal(spot.tick_size, 1, 2);
    EXPECT_FALSE(spot.min_price);
    EXPECT_FALSE(spot.price_scale);
    expect_decimal(spot.qty_step, 1, 6);
    expect_decimal(spot.min_order_qty, 48, 6);
    expect_decimal(spot.min_notional, 1, 0);
    expect_decimal(spot.max_notional, 2000000, 0);
    EXPECT_FALSE(spot.min_leverage);
    EXPECT_FALSE(spot.launch_time);
    EXPECT_FALSE(spot.funding_interval);
}

TEST_F(BybitRestParserTest, Option) {
    const auto page = instruments(R"({"retCode":0,"retMsg":"success","result":{"category":"option","nextPageCursor":"0%2C2","list":[{
        "symbol":"BTC-29DEC23-80000-C","status":"Trading","baseCoin":"BTC","quoteCoin":"USD","settleCoin":"USDC",
        "optionsType":"Call","launchTime":"1688630400000","deliveryTime":"1703836800000","deliveryFeeRate":"0.00015",
        "priceFilter":{"minPrice":"5","maxPrice":"10000000","tickSize":"5"},
        "lotSizeFilter":{"maxOrderQty":"500","minOrderQty":"0.01","qtyStep":"0.01"},"displayName":""}]},
        "retExtInfo":{},"time":1688873094448})");
    EXPECT_EQ(page.next_page_cursor, "0%2C2");
    ASSERT_EQ(page.instruments.size(), 1u);
    const auto& option = page.instruments[0];
    EXPECT_EQ(option.option_type, bybit::OptionType::Call);
    EXPECT_FALSE(option.contract_type);
    EXPECT_EQ(option.settle_coin, "USDC");
    EXPECT_EQ(option.delivery_time, 1703836800000ms);
    expect_decimal(option.tick_size, 5, 0);
    expect_decimal(option.qty_step, 1, 2);
}

TEST_F(BybitRestParserTest, ManyInstruments) {
    std::string list;
    for (int i = 0; i < 300; ++i) {
        list += (i == 0 ? "" : ",") + std::string(R"({"symbol":"S)") + std::to_string(i)
            + R"(","status":"Closed","baseCoin":"B","quoteCoin":"Q","priceFilter":{"tickSize":"0.1"},)"
            + R"("lotSizeFilter":{"maxOrderQty":"10","minOrderQty":"1","qtyStep":"1"}})";
    }
    const auto page = instruments(R"({"retCode":0,"retMsg":"OK","result":{"category":"linear","list":[)" + list + R"(]},"time":1})");
    ASSERT_EQ(page.instruments.size(), 300u);
    EXPECT_EQ(page.instruments[299].symbol, "S299");
    EXPECT_EQ(page.instruments[299].status, bybit::InstrumentStatus::Closed);
}

TEST_F(BybitRestParserTest, RejectionIsAResponseWithoutAResult) {
    const auto response = parser.instruments(
        R"({"retCode":10001,"retMsg":"params error: Category is invalid","result":{},"retExtInfo":{},"time":1735809771618})");
    ASSERT_TRUE(response);
    EXPECT_FALSE(response->ok());
    EXPECT_EQ(response->ret_code, 10001);
    EXPECT_EQ(response->ret_msg, "params error: Category is invalid");
    EXPECT_EQ(response->time, 1735809771618ms);
    EXPECT_TRUE(response->result.instruments.empty());
}

TEST_F(BybitRestParserTest, InvalidResponsesAreNamed) {
    EXPECT_EQ(error("<html>502 Bad Gateway</html>"), (ParseError{ParseErrc::invalid_json, ""}));
    EXPECT_EQ(error(R"({"retMsg":"OK"})"), (ParseError{ParseErrc::missing_field, "retCode"}));
    EXPECT_EQ(error(R"({"retCode":0,"retMsg":"OK","time":1})"), (ParseError{ParseErrc::missing_field, "result"}));
    EXPECT_EQ(error(R"({"retCode":0,"result":{"category":"linear","list":[{"symbol":"X","status":"Trading","baseCoin":"B",
        "quoteCoin":"Q","priceFilter":{"tickSize":"0.1"},"lotSizeFilter":{"maxOrderQty":"10","minOrderQty":"1"}}]}})"),
              (ParseError{ParseErrc::missing_field, "basePrecision"}));
    EXPECT_EQ(error(R"({"retCode":0,"result":{"category":"linear","list":[{"symbol":"X","status":"Halted","baseCoin":"B",
        "quoteCoin":"Q","priceFilter":{"tickSize":"0.1"},"lotSizeFilter":{"maxOrderQty":"10","minOrderQty":"1","qtyStep":"1"}}]}})"),
              (ParseError{ParseErrc::invalid_field, "status"}));
    EXPECT_EQ(error(R"({"retCode":0,"result":{"category":"linear","list":[{"symbol":"X","status":"Trading","baseCoin":"B",
        "quoteCoin":"Q","priceScale":"300","priceFilter":{"tickSize":"0.1"},"lotSizeFilter":{"maxOrderQty":"10","minOrderQty":"1","qtyStep":"1"}}]}})"),
              (ParseError{ParseErrc::invalid_field, "priceScale"}));
}
