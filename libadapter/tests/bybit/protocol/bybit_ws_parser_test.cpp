#include <gtest/gtest.h>

#include <chrono>
#include <string_view>
#include <variant>

#include "adapter/bybit/protocol/parser/WSParser.h"
#include "support/protocol_test_utils.h"

namespace {
    namespace bybit = scoof::bybit;
    using namespace std::chrono_literals;
    using bybit::ParseErrc;
    using bybit::ParseError;
    using scoof::protocol::Decimal;
    using scoof::protocol::test::expect_decimal;
    using scoof::protocol::test::parse_as;
    using scoof::protocol::test::parse_error;
}

class BybitParserTest: public testing::Test {
protected:
    bybit::WSParser parser;
};

// Answers to requests

TEST_F(BybitParserTest, SubscribeAnswer) {
    const auto response = parse_as<bybit::OpResponse>(parser,
        R"({"success":true,"ret_msg":"subscribe","conn_id":"2324d924-aa4d-45b0-a858-7b8be29ab52b","req_id":"10001","op":"subscribe"})");
    EXPECT_EQ(response.op, "subscribe");
    EXPECT_TRUE(response.success);
    EXPECT_EQ(response.ret_msg, "subscribe");
    EXPECT_EQ(response.req_id, "10001");
    EXPECT_EQ(response.conn_id, "2324d924-aa4d-45b0-a858-7b8be29ab52b");
}

TEST_F(BybitParserTest, FailedSubscribeAnswer) {
    const auto response = parse_as<bybit::OpResponse>(parser,
        R"({"success":false,"ret_msg":"error:handler not found","conn_id":"abc","req_id":"","op":"subscribe"})");
    EXPECT_FALSE(response.success);
    EXPECT_EQ(response.ret_msg, "error:handler not found");
}

TEST_F(BybitParserTest, PrivatePongHasArgsAndNoSuccess) {
    const auto response = parse_as<bybit::OpResponse>(parser,
        R"({"req_id":"","op":"pong","args":["1675418560633"],"conn_id":"cfcb4ocsvfriu23r3er0-1b"})");
    EXPECT_EQ(response.op, "pong");
    EXPECT_TRUE(response.success);
    ASSERT_EQ(response.args.size(), 1u);
    EXPECT_EQ(response.args[0], "1675418560633");
}

// Public topics

TEST_F(BybitParserTest, OrderBookSnapshot) {
    const auto book = parse_as<bybit::OrderBookUpdate>(parser, R"({
        "topic":"orderbook.50.BTCUSDT","type":"snapshot","ts":1672304484978,
        "data":{"s":"BTCUSDT","b":[["16493.50","0.006"],["16493.00","0.100"]],"a":[["16611.00","0.029"]],"u":18521288,"seq":7961638724},
        "cts":1672304484976})");
    EXPECT_EQ(book.symbol, "BTCUSDT");
    EXPECT_EQ(book.depth, 50u);
    EXPECT_EQ(book.type, bybit::UpdateType::Snapshot);
    EXPECT_EQ(book.ts, 1672304484978ms);
    EXPECT_EQ(book.cts, 1672304484976ms);
    ASSERT_EQ(book.bids.size(), 2u);
    expect_decimal(book.bids[0].price, 1649350, 2);
    expect_decimal(book.bids[0].size, 6, 3);
    expect_decimal(book.bids[1].price, 1649300, 2);
    ASSERT_EQ(book.asks.size(), 1u);
    expect_decimal(book.asks[0].price, 1661100, 2);
    EXPECT_EQ(book.update_id, 18521288u);
    EXPECT_EQ(book.seq, 7961638724u);
}

TEST_F(BybitParserTest, OrderBookDeltaMayHaveEmptySidesAndNoCts) {
    const auto book = parse_as<bybit::OrderBookUpdate>(parser, R"({
        "topic":"orderbook.1.ETHUSDT","type":"delta","ts":1687940967466,
        "data":{"s":"ETHUSDT","b":[],"a":[["1880.00","0"]],"u":177400507,"seq":66544703342}})");
    EXPECT_EQ(book.type, bybit::UpdateType::Delta);
    EXPECT_EQ(book.depth, 1u);
    EXPECT_EQ(book.cts, 0ms);
    EXPECT_TRUE(book.bids.empty());
    ASSERT_EQ(book.asks.size(), 1u);
    expect_decimal(book.asks[0].size, 0, 0);
}

TEST_F(BybitParserTest, PublicTrades) {
    const auto trades = parse_as<bybit::PublicTrades>(parser, R"({
        "topic":"publicTrade.BTCUSDT","type":"snapshot","ts":1672304486868,
        "data":[{"T":1672304486865,"s":"BTCUSDT","S":"Buy","v":"0.001","p":"16578.50","L":"PlusTick","i":"20f43950-d8dd-5b31-9112-a178eb6023af","BT":false,"seq":1783284617},
                {"T":1672304486866,"s":"BTCUSDT","S":"Sell","v":"2","p":"16578","i":"b2"}]})");
    EXPECT_EQ(trades.ts, 1672304486868ms);
    ASSERT_EQ(trades.trades.size(), 2u);

    const auto& first = trades.trades[0];
    EXPECT_EQ(first.time, 1672304486865ms);
    EXPECT_EQ(first.symbol, "BTCUSDT");
    EXPECT_EQ(first.side, bybit::Side::Buy);
    expect_decimal(first.size, 1, 3);
    expect_decimal(first.price, 1657850, 2);
    EXPECT_EQ(first.tick_direction, bybit::TickDirection::PlusTick);
    EXPECT_EQ(first.trade_id, "20f43950-d8dd-5b31-9112-a178eb6023af");
    EXPECT_FALSE(first.block_trade);
    EXPECT_EQ(first.seq, 1783284617u);

    const auto& second = trades.trades[1];
    EXPECT_EQ(second.side, bybit::Side::Sell);
    EXPECT_FALSE(second.tick_direction);
    EXPECT_EQ(second.seq, 0u);
}

TEST_F(BybitParserTest, Liquidations) {
    // As Bybit pushed it: Buy is a long liquidated, as the price fell.
    const auto liquidations = parse_as<bybit::Liquidations>(parser, R"({
        "topic":"allLiquidation.ENAUSDT","type":"snapshot","ts":1794063706848,
        "data":[{"T":1794063706448,"s":"ENAUSDT","S":"Buy","v":"14225","p":"0.15831"},
                {"T":1794063706500,"s":"ENAUSDT","S":"Sell","v":"0.5","p":"0.16"}]})");
    EXPECT_EQ(liquidations.ts, 1794063706848ms);
    ASSERT_EQ(liquidations.data.size(), 2u);

    const auto& first = liquidations.data[0];
    EXPECT_EQ(first.time, 1794063706448ms);
    EXPECT_EQ(first.symbol, "ENAUSDT");
    EXPECT_EQ(first.side, bybit::Side::Buy);
    expect_decimal(first.size, 14225, 0);
    expect_decimal(first.price, 15831, 5);
    EXPECT_EQ(liquidations.data[1].side, bybit::Side::Sell);
}

TEST_F(BybitParserTest, ALiquidationWithoutItsPriceIsUnreadable) {
    const auto parsed = parser.parse(R"({"topic":"allLiquidation.ENAUSDT","ts":1,"data":[{"T":1,"s":"ENAUSDT","S":"Buy","v":"1"}]})");
    ASSERT_FALSE(parsed);
    EXPECT_EQ(parsed.error().field, "p");
}

TEST_F(BybitParserTest, LinearTickerSnapshot) {
    const auto ticker = parse_as<bybit::Ticker>(parser, R"({
        "topic":"tickers.BTCUSDT","type":"snapshot",
        "data":{"symbol":"BTCUSDT","tickDirection":"PlusTick","price24hPcnt":"0.017103","lastPrice":"17216.00",
                "prevPrice24h":"16926.50","highPrice24h":"17281.50","lowPrice24h":"16915.00","prevPrice1h":"17238.00",
                "markPrice":"17217.33","indexPrice":"17227.36","openInterest":"68744.761","openInterestValue":"1183601235.91",
                "turnover24h":"1570383121.943499","volume24h":"91705.276","nextFundingTime":"1673280000000",
                "fundingRate":"-0.000212","bid1Price":"17215.50","bid1Size":"84.489","ask1Price":"17216.00","ask1Size":"83.020"},
        "cs":24987956059,"ts":1673272861686})");
    EXPECT_EQ(ticker.symbol, "BTCUSDT");
    EXPECT_EQ(ticker.type, bybit::UpdateType::Snapshot);
    EXPECT_EQ(ticker.ts, 1673272861686ms);
    EXPECT_EQ(ticker.cross_seq, 24987956059u);
    EXPECT_EQ(ticker.tick_direction, bybit::TickDirection::PlusTick);
    expect_decimal(ticker.last_price, 1721600, 2);
    expect_decimal(ticker.bid1_price, 1721550, 2);
    expect_decimal(ticker.ask1_size, 83020, 3);
    expect_decimal(ticker.funding_rate, -212, 6);
    expect_decimal(ticker.mark_price, 1721733, 2);
    EXPECT_EQ(ticker.next_funding_time, 1673280000000ms);
    EXPECT_FALSE(ticker.usd_index_price);
}

TEST_F(BybitParserTest, TickerDeltaHasOnlyWhatChanged) {
    const auto ticker = parse_as<bybit::Ticker>(parser, R"({
        "topic":"tickers.BTCUSDT","type":"delta",
        "data":{"symbol":"BTCUSDT","bid1Price":"17215.00"},"cs":24987956060,"ts":1673272861700})");
    EXPECT_EQ(ticker.type, bybit::UpdateType::Delta);
    expect_decimal(ticker.bid1_price, 1721500, 2);
    EXPECT_FALSE(ticker.last_price);
    EXPECT_FALSE(ticker.ask1_price);
    EXPECT_FALSE(ticker.next_funding_time);
}

TEST_F(BybitParserTest, OptionTickerBestBidAndAskAreReadIntoBid1AndAsk1) {
    const auto ticker = parse_as<bybit::Ticker>(parser, R"({
        "topic":"tickers.BTC-6JAN23-17500-C","type":"snapshot","ts":1672917511074,
        "data":{"symbol":"BTC-6JAN23-17500-C","bidPrice":"0","bidSize":"0","askPrice":"10","askSize":"5.1","lastPrice":"10"}})");
    expect_decimal(ticker.bid1_price, 0, 0);
    expect_decimal(ticker.ask1_price, 10, 0);
    expect_decimal(ticker.ask1_size, 51, 1);
}

TEST_F(BybitParserTest, Kline) {
    const auto update = parse_as<bybit::KlineUpdate>(parser, R"({
        "topic":"kline.5.BTCUSDT",
        "data":[{"start":1672324800000,"end":1672325099999,"interval":"5","open":"16649.5","close":"16677",
                 "high":"16677","low":"16608","volume":"2.081","turnover":"34666.4005","confirm":false,"timestamp":1672324988882}],
        "ts":1672324988882,"type":"snapshot"})");
    EXPECT_EQ(update.symbol, "BTCUSDT");
    EXPECT_EQ(update.interval, bybit::KlineInterval::Minute5);
    EXPECT_EQ(update.ts, 1672324988882ms);
    ASSERT_EQ(update.klines.size(), 1u);
    const auto& kline = update.klines[0];
    EXPECT_EQ(kline.start, 1672324800000ms);
    EXPECT_EQ(kline.end, 1672325099999ms);
    expect_decimal(kline.open, 166495, 1);
    expect_decimal(kline.close, 16677, 0);
    expect_decimal(kline.turnover, 346664005, 4);
    EXPECT_FALSE(kline.confirm);
}

// Private topics

TEST_F(BybitParserTest, Order) {
    const auto update = parse_as<bybit::OrderUpdate>(parser, R"({
        "id":"5923240c6880ab-c59f-420b-9adb-3639adc9dd90","topic":"order","creationTime":1672364262474,
        "data":[{"symbol":"ETH-30DEC22-1400-C","orderId":"5cf98598-39a7-459e-97bf-76ca765ee020","side":"Sell","orderType":"Market",
                 "cancelType":"UNKNOWN","price":"72.5","qty":"1","orderIv":"","timeInForce":"IOC","orderStatus":"Filled",
                 "orderLinkId":"","lastPriceOnCreated":"","reduceOnly":false,"leavesQty":"","leavesValue":"","cumExecQty":"1",
                 "cumExecValue":"75","avgPrice":"75","blockTradeId":"","positionIdx":0,"cumExecFee":"0.358635","closedPnl":"0",
                 "createdTime":"1672364262444","updatedTime":"1672364262457","rejectReason":"EC_NoError","stopOrderType":"",
                 "tpslMode":"","triggerPrice":"","takeProfit":"","stopLoss":"","category":"option","placeType":"price","smpType":"None"}]})");
    EXPECT_EQ(update.id, "5923240c6880ab-c59f-420b-9adb-3639adc9dd90");
    EXPECT_EQ(update.topic, "order");
    EXPECT_EQ(update.creation_time, 1672364262474ms);
    ASSERT_EQ(update.data.size(), 1u);

    const auto& order = update.data[0];
    EXPECT_EQ(order.category, bybit::Category::Option);
    EXPECT_EQ(order.symbol, "ETH-30DEC22-1400-C");
    EXPECT_EQ(order.order_id, "5cf98598-39a7-459e-97bf-76ca765ee020");
    EXPECT_EQ(order.order_link_id, "");
    EXPECT_EQ(order.side, bybit::Side::Sell);
    EXPECT_EQ(order.order_type, bybit::OrderType::Market);
    EXPECT_EQ(order.time_in_force, bybit::TimeInForce::IOC);
    EXPECT_EQ(order.status, bybit::OrderStatus::Filled);
    expect_decimal(order.price, 725, 1);
    expect_decimal(order.qty, 1, 0);
    expect_decimal(order.avg_price, 75, 0);
    EXPECT_FALSE(order.leaves_qty); // ""
    EXPECT_FALSE(order.trigger_price);
    expect_decimal(order.cum_exec_fee, 358635, 6);
    EXPECT_FALSE(order.reduce_only);
    EXPECT_EQ(order.cancel_type, "UNKNOWN");
    EXPECT_EQ(order.reject_reason, "EC_NoError");
    EXPECT_EQ(order.created_time, 1672364262444ms);
    EXPECT_EQ(order.updated_time, 1672364262457ms);
}

TEST_F(BybitParserTest, Execution) {
    const auto update = parse_as<bybit::ExecutionUpdate>(parser, R"({
        "id":"592324803b2785-26fa-4214-9963-bdd4727f07be","topic":"execution","creationTime":1672364174455,
        "data":[{"category":"linear","symbol":"XRPUSDT","execFee":"0.005061","execId":"7e2ae69c-4edf-5800-a352-893d52b446aa",
                 "execPrice":"0.3374","execQty":"25","execType":"Trade","execValue":"8.435","isMaker":false,"feeRate":"0.0006",
                 "tradeIv":"","markIv":"","blockTradeId":"","markPrice":"0.3391","indexPrice":"","underlyingPrice":"",
                 "leavesQty":"0","orderId":"f6e324ff-99c2-4e89-9739-3086e47f9381","orderLinkId":"","orderPrice":"0.3207",
                 "orderQty":"25","orderType":"Market","stopOrderType":"UNKNOWN","side":"Sell","execTime":"1672364174443",
                 "isLeverage":"0","closedSize":"","seq":4688002127}]})");
    ASSERT_EQ(update.data.size(), 1u);
    const auto& execution = update.data[0];
    EXPECT_EQ(execution.category, bybit::Category::Linear);
    EXPECT_EQ(execution.symbol, "XRPUSDT");
    EXPECT_EQ(execution.exec_id, "7e2ae69c-4edf-5800-a352-893d52b446aa");
    EXPECT_EQ(execution.side, bybit::Side::Sell);
    expect_decimal(execution.exec_price, 3374, 4);
    expect_decimal(execution.exec_qty, 25, 0);
    expect_decimal(execution.exec_fee, 5061, 6);
    expect_decimal(execution.fee_rate, 6, 4);
    EXPECT_FALSE(execution.is_maker);
    EXPECT_EQ(execution.exec_time, 1672364174443ms);
    EXPECT_EQ(execution.exec_type, "Trade");
    EXPECT_EQ(execution.order_type, bybit::OrderType::Market);
    EXPECT_FALSE(execution.index_price);
    EXPECT_FALSE(execution.closed_size);
    EXPECT_EQ(execution.seq, 4688002127u);
}

TEST_F(BybitParserTest, FastExecutionHasOnlyTheCoreFields) {
    const auto update = parse_as<bybit::ExecutionUpdate>(parser, R"({
        "topic":"execution.fast","creationTime":1716800399338,
        "data":[{"category":"linear","symbol":"ICPUSDT","execId":"3510f361-0add-5c7b-a2e7-9679810944fc","execPrice":"12.015",
                 "execQty":"3000","orderId":"443d63fa-b4c3-4297-b7b1-23bca88b04dc","isMaker":false,"orderLinkId":"test-00001",
                 "side":"Sell","execTime":"1716800399334","seq":34771365464}]})");
    EXPECT_EQ(update.topic, "execution.fast");
    EXPECT_EQ(update.id, "");
    ASSERT_EQ(update.data.size(), 1u);
    EXPECT_EQ(update.data[0].order_link_id, "test-00001");
    EXPECT_FALSE(update.data[0].exec_fee);
    EXPECT_FALSE(update.data[0].exec_type);
}

TEST_F(BybitParserTest, Position) {
    const auto update = parse_as<bybit::PositionUpdate>(parser, R"({
        "id":"1003076014fb7eedb-c7e6-45d6-a8c1-270f0169171a","topic":"position","creationTime":1697682317044,
        "data":[{"positionIdx":2,"tradeMode":0,"riskId":1,"riskLimitValue":"2000000","symbol":"BTCUSDT","side":"",
                 "size":"0","entryPrice":"0","leverage":"10","positionValue":"0","positionBalance":"0","markPrice":"28184.5",
                 "positionIM":"0","positionMM":"0","takeProfit":"0","stopLoss":"0","trailingStop":"0","unrealisedPnl":"0",
                 "cumRealisedPnl":"-25.06579337","curRealisedPnl":"0","createdTime":"1694402496913","updatedTime":"1697682317038",
                 "tpslMode":"Full","liqPrice":"","bustPrice":"","category":"linear","positionStatus":"Normal",
                 "adlRankIndicator":0,"autoAddMargin":0,"leverageSysUpdatedTime":"","mmrSysUpdatedTime":"","seq":8172241024,
                 "isReduceOnly":false}]})");
    ASSERT_EQ(update.data.size(), 1u);
    const auto& position = update.data[0];
    EXPECT_EQ(position.symbol, "BTCUSDT");
    EXPECT_FALSE(position.side); // "": no position
    expect_decimal(position.size, 0, 0);
    EXPECT_EQ(position.position_idx, 2);
    expect_decimal(position.leverage, 10, 0);
    expect_decimal(position.cum_realised_pnl, -2506579337, 8);
    EXPECT_FALSE(position.liq_price);
    EXPECT_EQ(position.position_status, "Normal");
    EXPECT_EQ(position.created_time, 1694402496913ms);
    EXPECT_EQ(position.seq, 8172241024u);
}

TEST_F(BybitParserTest, Wallet) {
    const auto update = parse_as<bybit::WalletUpdate>(parser, R"({
        "id":"592324d2bce751-ad38-48eb-8f42-4671d1fb4d4e","topic":"wallet","creationTime":1700034722104,
        "data":[{"accountIMRate":"0","accountMMRate":"0","totalEquity":"10262.91335023","totalWalletBalance":"9684.46297164",
                 "totalMarginBalance":"9684.46297164","totalAvailableBalance":"9556.6056555","totalPerpUPL":"0",
                 "totalInitialMargin":"0","totalMaintenanceMargin":"0","accountType":"UNIFIED",
                 "coin":[{"coin":"BTC","equity":"0.00102964","usdValue":"36.70759517","walletBalance":"0.00102964",
                          "availableToWithdraw":"0.00102964","availableToBorrow":"","borrowAmount":"0","accruedInterest":"0",
                          "totalOrderIM":"","totalPositionIM":"","totalPositionMM":"","unrealisedPnl":"0","cumRealisedPnl":"-0.00000973",
                          "bonus":"0","collateralSwitch":true,"marginCollateral":true,"locked":"0"}]}]})");
    ASSERT_EQ(update.data.size(), 1u);
    const auto& wallet = update.data[0];
    EXPECT_EQ(wallet.account_type, "UNIFIED");
    expect_decimal(wallet.total_equity, 1026291335023, 8);
    expect_decimal(wallet.total_available_balance, 95566056555, 7);
    ASSERT_EQ(wallet.coins.size(), 1u);
    EXPECT_EQ(wallet.coins[0].coin, "BTC");
    expect_decimal(wallet.coins[0].wallet_balance, 102964, 8);
    EXPECT_FALSE(wallet.coins[0].total_order_im);
    expect_decimal(wallet.coins[0].cum_realised_pnl, -973, 8);
}

TEST_F(BybitParserTest, CategoryTopicIsKept) {
    const auto update = parse_as<bybit::WalletUpdate>(parser,
        R"({"id":"x","topic":"wallet","creationTime":1,"data":[{"accountType":"UNIFIED"}]})");
    ASSERT_EQ(update.data.size(), 1u);
    EXPECT_TRUE(update.data[0].coins.empty());

    const auto orders = parse_as<bybit::OrderUpdate>(parser, R"({"id":"y","topic":"order.linear","creationTime":2,"data":[]})");
    EXPECT_EQ(orders.topic, "order.linear");
    EXPECT_TRUE(orders.data.empty());
}

// Errors

TEST_F(BybitParserTest, InvalidJson) {
    EXPECT_EQ(parse_error(parser, "{not json"), (ParseError{ParseErrc::invalid_json, ""}));
    EXPECT_EQ(parse_error(parser, "[1,2]"), (ParseError{ParseErrc::invalid_json, ""}));
    EXPECT_EQ(parse_error(parser, ""), (ParseError{ParseErrc::invalid_json, ""}));
}

TEST_F(BybitParserTest, NeitherTopicNorOpIsUnknown) {
    EXPECT_EQ(parse_error(parser, R"({"hello":1})"), (ParseError{ParseErrc::unknown_message, ""}));
}

TEST_F(BybitParserTest, UnreadTopicIsUnknown) {
    EXPECT_EQ(parse_error(parser, R"({"topic":"greeks","data":[]})"), (ParseError{ParseErrc::unknown_topic, "topic"}));
}

TEST_F(BybitParserTest, MissingFieldIsNamed) {
    EXPECT_EQ(parse_error(parser, R"({"topic":"orderbook.50.BTCUSDT","type":"snapshot","data":{"s":"BTCUSDT","b":[],"a":[]}})"),
              (ParseError{ParseErrc::missing_field, "ts"}));
    EXPECT_EQ(parse_error(parser, R"({"topic":"orderbook.50.BTCUSDT","type":"snapshot","ts":1,"data":{"s":"BTCUSDT","b":[]}})"),
              (ParseError{ParseErrc::missing_field, "a"}));
}

TEST_F(BybitParserTest, InvalidFieldIsNamed) {
    // A price that is not a decimal.
    EXPECT_EQ(parse_error(parser, R"({"topic":"orderbook.50.BTCUSDT","type":"snapshot","ts":1,"data":{"s":"BTCUSDT","b":[["abc","1"]],"a":[]}})"),
              (ParseError{ParseErrc::invalid_field, "b"}));
    // A side Bybit does not have.
    EXPECT_EQ(parse_error(parser, R"({"topic":"publicTrade.BTCUSDT","ts":1,"data":[{"T":1,"s":"BTCUSDT","S":"Up","v":"1","p":"1","i":"x"}]})"),
              (ParseError{ParseErrc::invalid_field, "S"}));
    // A depth that is not a number.
    EXPECT_EQ(parse_error(parser, R"({"topic":"orderbook.x.BTCUSDT","type":"snapshot","ts":1,"data":{"s":"BTCUSDT","b":[],"a":[]}})"),
              (ParseError{ParseErrc::invalid_field, "topic"}));
    // A time that is not a number.
    EXPECT_EQ(parse_error(parser, R"({"topic":"order","creationTime":"soon","data":[]})"),
              (ParseError{ParseErrc::invalid_field, "creationTime"}));
}

TEST_F(BybitParserTest, DepthMustBeAWholeNumber) {
    EXPECT_EQ(parse_error(parser, R"({"topic":"orderbook.50x.BTCUSDT","type":"snapshot","ts":1,"data":{"s":"BTCUSDT","b":[],"a":[]}})"),
              (ParseError{ParseErrc::invalid_field, "topic"}));
}

TEST_F(BybitParserTest, LevelMustBeAPair) {
    EXPECT_EQ(parse_error(parser, R"({"topic":"orderbook.50.BTCUSDT","type":"snapshot","ts":1,"data":{"s":"BTCUSDT","b":[["1","2","3"]],"a":[]}})"),
              (ParseError{ParseErrc::invalid_field, "b"}));
    EXPECT_EQ(parse_error(parser, R"({"topic":"orderbook.50.BTCUSDT","type":"snapshot","ts":1,"data":{"s":"BTCUSDT","b":[],"a":[["1",2]]}})"),
              (ParseError{ParseErrc::invalid_field, "a"}));
}

TEST_F(BybitParserTest, CountsUseTheWholeUnsignedRange) {
    const auto book = parse_as<bybit::OrderBookUpdate>(parser, R"({
        "topic":"orderbook.1.BTCUSDT","type":"delta","ts":1,
        "data":{"s":"BTCUSDT","b":[],"a":[],"u":18446744073709551615,"seq":"9223372036854775808"}})");
    EXPECT_EQ(book.update_id, 18446744073709551615u);
    EXPECT_EQ(book.seq, 9223372036854775808u);

    EXPECT_EQ(parse_error(parser, R"({"topic":"orderbook.1.BTCUSDT","type":"delta","ts":1,"data":{"s":"BTCUSDT","b":[],"a":[],"u":-1}})"),
              (ParseError{ParseErrc::invalid_field, "u"}));
}

TEST_F(BybitParserTest, FieldsAreFoundInAnyOrder) {
    // The readers ask for fields in Bybit's order; any other order must read the same.
    const auto trades = parse_as<bybit::PublicTrades>(parser, R"({
        "data":[{"seq":7,"BT":true,"i":"t1","L":"MinusTick","p":"2.5","v":"3","S":"Sell","s":"ETHUSDT","T":5}],
        "ts":9,"topic":"publicTrade.ETHUSDT"})");
    EXPECT_EQ(trades.ts, 9ms);
    ASSERT_EQ(trades.trades.size(), 1u);
    const auto& trade = trades.trades[0];
    EXPECT_EQ(trade.time, 5ms);
    EXPECT_EQ(trade.symbol, "ETHUSDT");
    EXPECT_EQ(trade.side, bybit::Side::Sell);
    expect_decimal(trade.size, 3, 0);
    expect_decimal(trade.price, 25, 1);
    EXPECT_EQ(trade.tick_direction, bybit::TickDirection::MinusTick);
    EXPECT_EQ(trade.trade_id, "t1");
    EXPECT_TRUE(trade.block_trade);
    EXPECT_EQ(trade.seq, 7u);
}

TEST_F(BybitParserTest, NullIsAbsent) {
    EXPECT_EQ(parse_error(parser, R"({"topic":"publicTrade.BTCUSDT","ts":null,"data":[]})"),
              (ParseError{ParseErrc::missing_field, "ts"}));
    const auto ticker = parse_as<bybit::Ticker>(parser,
        R"({"topic":"tickers.BTCUSDT","type":"delta","data":{"symbol":"BTCUSDT","lastPrice":null},"cs":null,"ts":1})");
    EXPECT_FALSE(ticker.last_price);
    EXPECT_EQ(ticker.cross_seq, 0u);
}

TEST_F(BybitParserTest, ParserIsReusedAcrossFramesOfAnySize) {
    // A long frame, then a short one: the second must not see the first's leftovers.
    std::string bids;
    for (int i = 0; i < 200; ++i) {
        bids += (i == 0 ? "" : ",") + std::string(R"(["100.5","1"])");
    }
    const auto big = parse_as<bybit::OrderBookUpdate>(parser,
        R"({"topic":"orderbook.200.BTCUSDT","type":"snapshot","ts":1,"data":{"s":"BTCUSDT","b":[)" + bids + R"(],"a":[],"u":1,"seq":1}})");
    EXPECT_EQ(big.bids.size(), 200u);

    const auto small = parse_as<bybit::OpResponse>(parser, R"({"op":"pong"})");
    EXPECT_EQ(small.op, "pong");
}
