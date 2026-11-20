#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "adapter/bybit/protocol/parser/RestParser.h"
#include "support/protocol_test_utils.h"

namespace {
    namespace bybit = scoof::bybit;
    using namespace std::chrono_literals;
    using bybit::ParseErrc;
    using bybit::ParseError;
    using scoof::protocol::Decimal;
    using scoof::protocol::test::expect_decimal;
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
        "maxOrderQty":"71.73956243","minOrderAmt":"1","maxOrderAmt":"2000000","maxLimitOrderQty":"71.73956243",
        "maxMarketOrderQty":"120"},"priceFilter":{"tickSize":"0.01"},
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
    expect_decimal(spot.max_market_order_qty, 120, 0); // maxMarketOrderQty, where linear has maxMktOrderQty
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

TEST_F(BybitRestParserTest, KlineHistoryIsNewestFirst) {
    const auto response = parser.kline_history(R"({"retCode":0,"retMsg":"OK","result":{"symbol":"BTCUSD","category":"inverse",
        "list":[["1670608800000","17071","17073","17027","17055.5","268611","15.74462667"],
                ["1670605200000","17071.5","17071.5","17061","17071","4177","0.24469757"]]},"retExtInfo":{},"time":1672025956592})");
    ASSERT_TRUE(response) << to_string(response.error().errc) << " at " << response.error().field;
    ASSERT_TRUE(response->ok());
    const auto& history = response->result;
    EXPECT_EQ(history.symbol, "BTCUSD");
    EXPECT_EQ(history.category, bybit::Category::Inverse);
    ASSERT_EQ(history.klines.size(), 2u);
    const auto& newest = history.klines[0];
    EXPECT_EQ(newest.start, 1670608800000ms);
    expect_decimal(newest.open, 17071, 0);
    expect_decimal(newest.high, 17073, 0);
    expect_decimal(newest.low, 17027, 0);
    expect_decimal(newest.close, 170555, 1);
    expect_decimal(newest.volume, 268611, 0);
    expect_decimal(newest.turnover, 1574462667, 8);
    EXPECT_EQ(history.klines[1].start, 1670605200000ms);
}

TEST_F(BybitRestParserTest, KlineMustHaveSevenStrings) {
    const auto error = [&](const std::string_view list) {
        const auto response = parser.kline_history(std::string(R"({"retCode":0,"result":{"symbol":"X","category":"linear","list":[)") + std::string(list) + "]}}");
        EXPECT_FALSE(response) << "parsed";
        return response ? ParseError{} : response.error();
    };
    EXPECT_EQ(error(R"(["1","1","1","1","1","1"])"), (ParseError{ParseErrc::invalid_field, "list"}));
    EXPECT_EQ(error(R"(["1","1","1","1","1","1",1])"), (ParseError{ParseErrc::invalid_field, "list"}));
    EXPECT_EQ(error(R"(["soon","1","1","1","1","1","1"])"), (ParseError{ParseErrc::invalid_field, "list"}));
    EXPECT_EQ(error(R"(["1","1","x","1","1","1","1"])"), (ParseError{ParseErrc::invalid_field, "list"}));
}

TEST_F(BybitRestParserTest, RecentTradesReadAsPublicTrades) {
    const auto response = parser.recent_trades(R"({"retCode":0,"retMsg":"OK","result":{"category":"spot",
        "list":[{"execId":"2100000000007764263","symbol":"BTCUSDT","price":"16618.49","size":"0.00012","side":"Buy",
                 "time":"1672052955758","isBlockTrade":false}]},"retExtInfo":{},"time":1672053054358})");
    ASSERT_TRUE(response) << to_string(response.error().errc) << " at " << response.error().field;
    ASSERT_TRUE(response->ok());
    EXPECT_EQ(response->result.category, bybit::Category::Spot);
    ASSERT_EQ(response->result.trades.size(), 1u);
    const auto& trade = response->result.trades[0];
    EXPECT_EQ(trade.trade_id, "2100000000007764263");
    EXPECT_EQ(trade.symbol, "BTCUSDT");
    expect_decimal(trade.price, 1661849, 2);
    expect_decimal(trade.size, 12, 5);
    EXPECT_EQ(trade.side, bybit::Side::Buy);
    EXPECT_EQ(trade.time, 1672052955758ms);
    EXPECT_FALSE(trade.block_trade);
    EXPECT_FALSE(trade.tick_direction);
    EXPECT_EQ(trade.seq, 0u);
}

TEST_F(BybitRestParserTest, ServerTime) {
    const auto response = parser.server_time(R"({"retCode":0,"retMsg":"OK","result":{"timeSecond":"1688639403",
        "timeNano":"1688639403423213947"},"retExtInfo":{},"time":1688639403423})");
    ASSERT_TRUE(response);
    ASSERT_TRUE(response->ok());
    EXPECT_EQ(response->result.seconds, std::chrono::seconds(1688639403));
    EXPECT_EQ(response->result.nanoseconds, std::chrono::nanoseconds(1688639403423213947));
    EXPECT_EQ(response->time, 1688639403423ms);
}

TEST_F(BybitRestParserTest, NewEndpointsReportRejections) {
    const auto response = parser.kline_history(R"({"retCode":10001,"retMsg":"Invalid period!","result":{},"retExtInfo":{},"time":1})");
    ASSERT_TRUE(response);
    EXPECT_FALSE(response->ok());
    EXPECT_EQ(response->ret_msg, "Invalid period!");
    EXPECT_TRUE(response->result.klines.empty());
}


TEST_F(BybitRestParserTest, OrderAckHasTheOrdersIds) {
    const auto response = parser.order_ack(R"({"retCode":0,"retMsg":"OK","result":{"orderId":"1321003749386327552","orderLinkId":"abc1"},)"
                                           R"("retExtInfo":{},"time":1672211918471})");
    ASSERT_TRUE(response) << to_string(response.error().errc) << " at '" << response.error().field << "'";
    ASSERT_TRUE(response->ok());
    EXPECT_EQ(response->result.order_id, "1321003749386327552");
    EXPECT_EQ(response->result.order_link_id, "abc1");
    EXPECT_EQ(response->time, std::chrono::milliseconds(1672211918471));
}

TEST_F(BybitRestParserTest, ARefusedOrderHasItsReasonAndNoIds) {
    const auto response = parser.order_ack(R"({"retCode":110007,"retMsg":"ab not enough for new order","result":{},"retExtInfo":{},"time":1})");
    ASSERT_TRUE(response);
    EXPECT_FALSE(response->ok());
    EXPECT_EQ(response->ret_code, 110007);
    EXPECT_EQ(response->ret_msg, "ab not enough for new order");
    EXPECT_TRUE(response->result.order_id.empty());
}

TEST_F(BybitRestParserTest, OrdersPageItemsTakeThePagesCategory) {
    const auto response = parser.orders(R"({"retCode":0,"retMsg":"OK","result":{"list":[{"orderId":"fd4300ae","orderLinkId":"abc1",)"
                                        R"("blockTradeId":"","symbol":"ETHUSDT","price":"1600.00","qty":"0.10","side":"Buy","isLeverage":"","positionIdx":0,)"
                                        R"("orderStatus":"PartiallyFilled","cancelType":"UNKNOWN","rejectReason":"EC_NoError","avgPrice":"1600.00",)"
                                        R"("leavesQty":"0.06","leavesValue":"96","cumExecQty":"0.04","cumExecValue":"64","cumExecFee":"0.0384",)"
                                        R"("timeInForce":"GTC","orderType":"Limit","stopOrderType":"","orderIv":"","triggerPrice":"0.00",)"
                                        R"("takeProfit":"0.00","stopLoss":"0.00","triggerDirection":0,"reduceOnly":false,"createdTime":"1684738540559",)"
                                        R"("updatedTime":"1684738540561"}],"nextPageCursor":"page_args%3Dfd4300ae","category":"linear"},)"
                                        R"("retExtInfo":{},"time":1684766282976})");
    ASSERT_TRUE(response) << to_string(response.error().errc) << " at '" << response.error().field << "'";
    ASSERT_TRUE(response->ok());
    EXPECT_EQ(response->result.category, bybit::Category::Linear);
    EXPECT_EQ(response->result.next_page_cursor, "page_args%3Dfd4300ae");
    ASSERT_EQ(response->result.orders.size(), 1u);
    const auto& order = response->result.orders[0];
    EXPECT_EQ(order.category, bybit::Category::Linear);
    EXPECT_EQ(order.symbol, "ETHUSDT");
    EXPECT_EQ(order.order_link_id, "abc1");
    EXPECT_EQ(order.status, bybit::OrderStatus::PartiallyFilled);
    expect_decimal(*order.cum_exec_qty, 4, 2);

    // None: the last page, empty.
    const auto none = parser.orders(R"({"retCode":0,"retMsg":"OK","result":{"list":[],"nextPageCursor":"","category":"spot"},"time":1})");
    ASSERT_TRUE(none);
    EXPECT_TRUE(none->result.orders.empty());
    EXPECT_TRUE(none->result.next_page_cursor.empty());
}

TEST_F(BybitRestParserTest, PositionsPageItemsTakeThePagesCategory) {
    const auto response = parser.positions(R"({"retCode":0,"retMsg":"OK","result":{"list":[{"positionIdx":0,"riskId":1,"riskLimitValue":"150",)"
                                           R"("symbol":"BTCUSDT","side":"Sell","size":"0.010","avgPrice":"65000.00","positionValue":"650","tradeMode":0,)"
                                           R"("autoAddMargin":0,"positionStatus":"Normal","leverage":"10","markPrice":"64900.00","liqPrice":"",)"
                                           R"("bustPrice":"","positionIM":"65","positionMM":"3","positionBalance":"65","takeProfit":"0.00",)"
                                           R"("stopLoss":"0.00","trailingStop":"0.00","sessionAvgPrice":"","delta":"","gamma":"","vega":"","theta":"",)"
                                           R"("unrealisedPnl":"1","curRealisedPnl":"-0.39","cumRealisedPnl":"-0.39","adlRankIndicator":2,"isReduceOnly":false,)"
                                           R"("createdTime":"1676538056258","updatedTime":"1697673600012","seq":4688002127}],"nextPageCursor":"",)"
                                           R"("category":"linear"},"retExtInfo":{},"time":1697684980172})");
    ASSERT_TRUE(response) << to_string(response.error().errc) << " at '" << response.error().field << "'";
    ASSERT_EQ(response->result.positions.size(), 1u);
    const auto& position = response->result.positions[0];
    EXPECT_EQ(position.category, bybit::Category::Linear);
    EXPECT_EQ(position.symbol, "BTCUSDT");
    EXPECT_EQ(position.side, bybit::Side::Sell);
    expect_decimal(position.size, 10, 3);
}

TEST_F(BybitRestParserTest, WalletBalanceHasEachWalletAsTheTopicSendsIt) {
    const auto response = parser.wallet_balance(R"({"retCode":0,"retMsg":"OK","result":{"list":[{"totalEquity":"3.31216591","accountIMRate":"0",)"
                                                R"("totalMarginBalance":"3.00326056","totalInitialMargin":"0","accountType":"UNIFIED",)"
                                                R"("totalAvailableBalance":"3.00326056","accountMMRate":"0","totalPerpUPL":"0",)"
                                                R"("totalWalletBalance":"3.00326056","accountLTV":"0","totalMaintenanceMargin":"0",)"
                                                R"("coin":[{"availableToBorrow":"3","bonus":"0","accruedInterest":"0","availableToWithdraw":"0",)"
                                                R"("totalOrderIM":"0","equity":"0.02457540","totalPositionMM":"0","usdValue":"1597.4","spotHedgingQty":"0",)"
                                                R"("unrealisedPnl":"0","collateralSwitch":true,"borrowAmount":"0.0","totalPositionIM":"0",)"
                                                R"("walletBalance":"0.02457540","cumRealisedPnl":"0","locked":"0.01000000","marginCollateral":true,)"
                                                R"("coin":"BTC"}]}]},"retExtInfo":{},"time":1690872862481})");
    ASSERT_TRUE(response) << to_string(response.error().errc) << " at '" << response.error().field << "'";
    ASSERT_EQ(response->result.wallets.size(), 1u);
    const auto& wallet = response->result.wallets[0];
    EXPECT_EQ(wallet.account_type, "UNIFIED");
    ASSERT_EQ(wallet.coins.size(), 1u);
    EXPECT_EQ(wallet.coins[0].coin, "BTC");
    expect_decimal(wallet.coins[0].wallet_balance, 2457540, 8);
    expect_decimal(wallet.coins[0].locked, 1000000, 8);
}

TEST_F(BybitRestParserTest, ExecutionsPageItemsTakeThePagesCategory) {
    const auto response = parser.executions(R"({"retCode":0,"retMsg":"OK","result":{"nextPageCursor":"","category":"linear","list":[{"symbol":"BTCUSDT",)"
                                            R"("orderType":"Limit","underlyingPrice":"","orderLinkId":"abc1","side":"Buy","indexPrice":"","orderId":"o1",)"
                                            R"("stopOrderType":"UNKNOWN","leavesQty":"0","execTime":"1672221263862","feeCurrency":"","isMaker":false,)"
                                            R"("execFee":"0.071","feeRate":"0.0006","execId":"e1","tradeIv":"","blockTradeId":"","markPrice":"65000",)"
                                            R"("execPrice":"65000.00","markIv":"","orderQty":"0.010","orderPrice":"65000.00","execValue":"650",)"
                                            R"("execType":"Trade","execQty":"0.010","closedSize":"","seq":4688002127}]},"time":1672283754510})");
    ASSERT_TRUE(response) << to_string(response.error().errc) << " at '" << response.error().field << "'";
    ASSERT_EQ(response->result.executions.size(), 1u);
    const auto& execution = response->result.executions[0];
    EXPECT_EQ(execution.category, bybit::Category::Linear);
    EXPECT_EQ(execution.exec_id, "e1");
    EXPECT_EQ(execution.order_link_id, "abc1");
    expect_decimal(execution.exec_qty, 10, 3);
}
