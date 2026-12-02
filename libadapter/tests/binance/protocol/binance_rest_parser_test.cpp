#include <gtest/gtest.h>

#include <chrono>
#include <string_view>

#include "adapter/binance/protocol/parser/RestParser.h"
#include "support/protocol_test_utils.h"

namespace {
    namespace binance = scoof::binance;
    using namespace std::chrono_literals;
    using binance::ParseErrc;
    using scoof::protocol::test::expect_decimal;

    // A contract as exchangeInfo listed it on 2026-12-02, with a filter and a type the parser
    // has no use for.
    constexpr std::string_view EXCHANGE_INFO = R"({"timezone":"UTC","serverTime":1796203882979,"futuresType":"U_MARGINED",
        "rateLimits":[{"rateLimitType":"REQUEST_WEIGHT","interval":"MINUTE","intervalNum":1,"limit":2400}],"exchangeFilters":[],
        "assets":[{"asset":"USDT","marginAvailable":true,"autoAssetExchange":"-10000"}],
        "symbols":[{"symbol":"BTCUSDT","pair":"BTCUSDT","contractType":"PERPETUAL","deliveryDate":4133404800000,
        "onboardDate":1567965300000,"status":"TRADING","maintMarginPercent":"2.5000","requiredMarginPercent":"5.0000",
        "baseAsset":"BTC","quoteAsset":"USDT","marginAsset":"USDT","pricePrecision":2,"quantityPrecision":3,
        "baseAssetPrecision":8,"quotePrecision":8,"underlyingType":"COIN","underlyingSubType":["PoW","Crypto"],
        "triggerProtect":"0.0300","liquidationFee":"0.012500","marketTakeBound":"0.03","maxMoveOrderLimit":10000,
        "filters":[{"filterType":"PRICE_FILTER","minPrice":"556.80","maxPrice":"4529764","tickSize":"0.10"},
        {"minQty":"0.001","filterType":"LOT_SIZE","maxQty":"1000","stepSize":"0.001"},
        {"stepSize":"0.001","filterType":"MARKET_LOT_SIZE","minQty":"0.001","maxQty":"120"},
        {"limit":200,"filterType":"MAX_NUM_ORDERS"},{"filterType":"MIN_NOTIONAL","notional":"50"},
        {"multiplierDecimal":"4","multiplierUp":"1.0300","filterType":"PERCENT_PRICE","multiplierDown":"0.9700"},
        {"filterType":"POSITION_RISK_CONTROL","positionControlSide":"NONE"}],
        "orderTypes":["LIMIT","MARKET"],"timeInForce":["GTC","IOC","FOK","GTX","GTD"],"permissionSets":["GRID"]},
        {"symbol":"NEWUSDT","pair":"NEWUSDT","contractType":"SOMETHING_NEW","deliveryDate":4133404800000,"onboardDate":1,
        "status":"NEW_STATUS","baseAsset":"NEW","quoteAsset":"USDT","marginAsset":"USDT","underlyingType":"EQUITY",
        "filters":[{"filterType":"PRICE_FILTER","minPrice":"0.01","maxPrice":"100","tickSize":"0.01"},
        {"filterType":"LOT_SIZE","minQty":"1","maxQty":"1000","stepSize":"1"}]}]})";
}

class BinanceRestParserTest: public testing::Test {
protected:
    binance::RestParser parser;
};

TEST_F(BinanceRestParserTest, ExchangeInfo) {
    const auto response = parser.exchange_info(EXCHANGE_INFO);
    ASSERT_TRUE(response) << to_string(response.error().errc) << " at " << response.error().field;
    ASSERT_TRUE(response->ok());
    EXPECT_EQ(response->result.server_time, 1796203882979ms);
    ASSERT_EQ(response->result.symbols.size(), 2u);

    const auto& btc = response->result.symbols[0];
    EXPECT_EQ(btc.symbol, "BTCUSDT");
    EXPECT_EQ(btc.contract_type, binance::ContractType::Perpetual);
    EXPECT_EQ(btc.status, binance::ContractStatus::Trading);
    EXPECT_EQ(btc.onboard_date, 1567965300000ms);
    EXPECT_EQ(btc.base_asset, "BTC");
    EXPECT_EQ(btc.quote_asset, "USDT");
    EXPECT_EQ(btc.margin_asset, "USDT");
    EXPECT_EQ(btc.underlying_type, "COIN");
    expect_decimal(btc.tick_size, 10, 2);
    expect_decimal(btc.min_price, 55680, 2);
    expect_decimal(btc.step_size, 1, 3);
    expect_decimal(btc.min_quantity, 1, 3);
    expect_decimal(btc.max_quantity, 1000, 0);
    expect_decimal(btc.max_market_quantity, 120, 0);
    expect_decimal(btc.min_notional, 50, 0);

    // What the parser does not know of it is nothing, and the list still reads.
    const auto& other = response->result.symbols[1];
    EXPECT_FALSE(other.contract_type);
    EXPECT_FALSE(other.status);
    EXPECT_FALSE(other.min_notional);
}

TEST_F(BinanceRestParserTest, Depth) {
    const auto response = parser.depth(R"({"lastUpdateId":12305630721499,"E":1796203883432,"T":1796203883428,
        "bids":[["59844.10","5.339"],["59844.00","1.470"]],"asks":[["59844.20","0.756"]]})");
    ASSERT_TRUE(response);
    EXPECT_EQ(response->result.last_update_id, 12305630721499u);
    EXPECT_EQ(response->result.time, 1796203883428ms);
    ASSERT_EQ(response->result.bids.size(), 2u);
    expect_decimal(response->result.bids[1].price, 5984400, 2);
    ASSERT_EQ(response->result.asks.size(), 1u);
    expect_decimal(response->result.asks[0].size, 756, 3);
}

TEST_F(BinanceRestParserTest, Klines) {
    const auto response = parser.klines(R"([[1796203800000,"59816.20","59842.00","59805.00","59841.80","243.268",1796203859999,
        "14553509.35160",5692,"118.788","7106479.48980","0"],[1796203860000,"59842.00","59848.00","59814.40","59844.20","70.948",
        1796203919999,"4244992.99040",1962,"30.056","1798289.65080","0"]])");
    ASSERT_TRUE(response);
    ASSERT_EQ(response->result.klines.size(), 2u);
    const auto& first = response->result.klines[0];
    EXPECT_EQ(first.start, 1796203800000ms);
    EXPECT_EQ(first.end, 1796203859999ms);
    expect_decimal(first.open, 5981620, 2);
    expect_decimal(first.high, 5984200, 2);
    expect_decimal(first.low, 5980500, 2);
    expect_decimal(first.close, 5984180, 2);
    expect_decimal(first.volume, 243268, 3);
}

TEST_F(BinanceRestParserTest, AggTrades) {
    const auto response = parser.agg_trades(R"([{"a":3562474692,"p":"59800.00","q":"0.001","nq":"0.001","f":8370897045,
        "l":8370897045,"T":1796204246619,"m":false}])");
    ASSERT_TRUE(response);
    ASSERT_EQ(response->result.trades.size(), 1u);
    EXPECT_EQ(response->result.trades[0].id, 3562474692u);
    EXPECT_TRUE(response->result.trades[0].symbol.empty());
    EXPECT_FALSE(response->result.trades[0].buyer_maker);
}

TEST_F(BinanceRestParserTest, ARefusal) {
    const auto response = parser.depth(R"({"code":-1121,"msg":"Invalid symbol."})");
    ASSERT_TRUE(response);
    EXPECT_FALSE(response->ok());
    EXPECT_EQ(response->code, -1121);
    EXPECT_EQ(response->msg, "Invalid symbol.");

    // A refusal of a list is an object too.
    const auto klines = parser.klines(R"({"code":-1130,"msg":"Data sent for parameter 'limit' is not valid."})");
    ASSERT_TRUE(klines);
    EXPECT_FALSE(klines->ok());
}

TEST_F(BinanceRestParserTest, OrderAndOrders) {
    constexpr std::string_view ORDER = R"({"orderId":22542179,"symbol":"BTCUSDT","status":"NEW","clientOrderId":"scoof-7",
        "price":"0","avgPrice":"0.00000","origQty":"10","executedQty":"0","cumQty":"0","cumQuote":"0","timeInForce":"GTC",
        "type":"TRAILING_STOP_MARKET","reduceOnly":false,"closePosition":false,"side":"SELL","positionSide":"BOTH",
        "stopPrice":"9300","workingType":"CONTRACT_PRICE","priceProtect":false,"origType":"TRAILING_STOP_MARKET",
        "priceMatch":"NONE","selfTradePreventionMode":"NONE","goodTillDate":0,"updateTime":1566818724722})";
    const auto order = parser.order(ORDER);
    ASSERT_TRUE(order);
    EXPECT_EQ(order->result.order_id, 22542179u);
    EXPECT_EQ(order->result.client_order_id, "scoof-7");
    EXPECT_EQ(order->result.status, binance::OrderStatus::New);
    EXPECT_EQ(order->result.type, binance::OrderType::TrailingStopMarket);
    EXPECT_EQ(order->result.side, binance::Side::Sell);
    expect_decimal(order->result.stop_price, 9300, 0);
    EXPECT_FALSE(order->result.time);
    EXPECT_EQ(order->result.update_time, 1566818724722ms);

    const auto orders = parser.orders("[" + std::string(ORDER) + "]");
    ASSERT_TRUE(orders);
    EXPECT_EQ(orders->result.orders.size(), 1u);
}

TEST_F(BinanceRestParserTest, PositionsBalancesAndIncome) {
    const auto positions = parser.positions(R"([{"symbol":"ADAUSDT","positionSide":"BOTH","positionAmt":"30","entryPrice":"0.385",
        "breakEvenPrice":"0.385077","markPrice":"0.41047590","unRealizedProfit":"0.76427700","liquidationPrice":"0",
        "isolatedMargin":"0","notional":"12.31427700","marginAsset":"USDT","isolatedWallet":"0","initialMargin":"0.61571385",
        "maintMargin":"0.08004280","positionInitialMargin":"0.61571385","openOrderInitialMargin":"0","adl":2,
        "bidNotional":"0","askNotional":"0","updateTime":1720736417660}])");
    ASSERT_TRUE(positions);
    ASSERT_EQ(positions->result.positions.size(), 1u);
    EXPECT_EQ(positions->result.positions[0].symbol, "ADAUSDT");
    expect_decimal(positions->result.positions[0].amount, 30, 0);
    expect_decimal(positions->result.positions[0].entry_price, 385, 3);

    const auto balances = parser.balances(R"([{"accountAlias":"SgsR","asset":"USDT","balance":"122607.35137903",
        "crossWalletBalance":"23.72469206","crossUnPnl":"0.00000000","availableBalance":"23.72469206",
        "maxWithdrawAmount":"23.72469206","marginAvailable":true,"updateTime":1617939110373}])");
    ASSERT_TRUE(balances);
    ASSERT_EQ(balances->result.balances.size(), 1u);
    expect_decimal(balances->result.balances[0].balance, 12260735137903, 8);

    const auto incomes = parser.incomes(R"([{"symbol":"BTCUSDT","incomeType":"FUNDING_FEE","income":"-0.01000000","asset":"USDT",
        "info":"","time":1570636800000,"tranId":9689322392,"tradeId":""}])");
    ASSERT_TRUE(incomes);
    ASSERT_EQ(incomes->result.entries.size(), 1u);
    EXPECT_EQ(incomes->result.entries[0].income_type, "FUNDING_FEE");
    expect_decimal(incomes->result.entries[0].income, -1000000, 8);
    EXPECT_EQ(incomes->result.entries[0].tran_id, 9689322392u);
}

TEST_F(BinanceRestParserTest, AccountTrades) {
    // The fill of Binance's docs; the commission read with its sign, as written.
    const auto trades = parser.account_trades(R"([{"buyer":false,"commission":"-0.07819010","commissionAsset":"USDT","id":698759,
        "maker":false,"orderId":25851813,"price":"7819.01","qty":"0.002","quoteQty":"15.63802","realizedPnl":"-0.91539999",
        "side":"SELL","positionSide":"BOTH","symbol":"BTCUSDT","time":1569514978020}])");
    ASSERT_TRUE(trades);
    ASSERT_TRUE(trades->ok());
    ASSERT_EQ(trades->result.trades.size(), 1u);
    const auto& trade = trades->result.trades[0];
    EXPECT_EQ(trade.symbol, "BTCUSDT");
    EXPECT_EQ(trade.id, 698759u);
    EXPECT_EQ(trade.order_id, 25851813u);
    EXPECT_EQ(trade.side, binance::Side::Sell);
    EXPECT_EQ(trade.position_side, binance::PositionSide::Both);
    expect_decimal(trade.price, 781901, 2);
    expect_decimal(trade.quantity, 2, 3);
    expect_decimal(trade.commission, -7819010, 8);
    EXPECT_EQ(trade.commission_asset, "USDT");
    EXPECT_EQ(trade.time, 1569514978020ms);
    EXPECT_FALSE(trade.maker);

    const auto none = parser.account_trades("[]");
    ASSERT_TRUE(none);
    EXPECT_TRUE(none->result.trades.empty());
}

TEST_F(BinanceRestParserTest, SmallAnswers) {
    const auto time = parser.server_time(R"({"serverTime":1796203882979})");
    ASSERT_TRUE(time);
    EXPECT_EQ(time->result.server_time, 1796203882979ms);

    const auto key = parser.listen_key(R"({"listenKey":"pqia91ma19a5s61cv6a81va65sdf19v8a65a1a5s61cv6a81va65sdf19v8a65a1"})");
    ASSERT_TRUE(key);
    EXPECT_EQ(key->result.listen_key.size(), 64u);

    const auto mode = parser.position_mode(R"({"dualSidePosition":true})");
    ASSERT_TRUE(mode);
    EXPECT_TRUE(mode->result.dual_side_position);
}

TEST_F(BinanceRestParserTest, Errors) {
    const auto json = parser.depth("<html>");
    ASSERT_FALSE(json);
    EXPECT_EQ(json.error().errc, ParseErrc::invalid_json);

    const auto shape = parser.klines(R"([[1,"1"]])");
    ASSERT_FALSE(shape);
    EXPECT_EQ(shape.error().errc, ParseErrc::invalid_field);

    const auto missing = parser.depth(R"({"E":1,"T":1,"bids":[],"asks":[]})");
    ASSERT_FALSE(missing);
    EXPECT_EQ(missing.error().field, "lastUpdateId");
}
