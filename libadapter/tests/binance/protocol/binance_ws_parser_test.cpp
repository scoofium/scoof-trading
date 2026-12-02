#include <gtest/gtest.h>

#include <chrono>
#include <string_view>

#include "adapter/binance/protocol/parser/WSParser.h"
#include "support/protocol_test_utils.h"

namespace {
    namespace binance = scoof::binance;
    using namespace std::chrono_literals;
    using binance::ParseErrc;
    using scoof::protocol::test::expect_decimal;
    using scoof::protocol::test::parse_as;
    using scoof::protocol::test::parse_error;
}

class BinanceWSParserTest: public testing::Test {
protected:
    binance::WSParser parser;
};

TEST_F(BinanceWSParserTest, AggTrade) {
    const auto trade = parse_as<binance::AggTrade>(parser, R"({"e":"aggTrade","E":1796204246620,"s":"BTCUSDT","a":3562474692,
        "p":"59800.00","q":"0.001","nq":"0.001","f":8370897045,"l":8370897045,"T":1796204246619,"m":true,"st":1})");
    EXPECT_EQ(trade.event_time, 1796204246620ms);
    EXPECT_EQ(trade.symbol, "BTCUSDT");
    EXPECT_EQ(trade.id, 3562474692u);
    expect_decimal(trade.price, 5980000, 2);
    expect_decimal(trade.quantity, 1, 3);
    EXPECT_EQ(trade.first_trade_id, 8370897045u);
    EXPECT_EQ(trade.last_trade_id, 8370897045u);
    EXPECT_EQ(trade.time, 1796204246619ms);
    EXPECT_TRUE(trade.buyer_maker);
}

TEST_F(BinanceWSParserTest, BookTicker) {
    const auto ticker = parse_as<binance::BookTicker>(parser, R"({"e":"bookTicker","u":400900217,"E":1568014460893,"T":1568014460891,
        "s":"BNBUSDT","b":"25.35190000","B":"31.21000000","a":"25.36520000","A":"40.66000000"})");
    EXPECT_EQ(ticker.update_id, 400900217u);
    EXPECT_EQ(ticker.time, 1568014460891ms);
    EXPECT_EQ(ticker.symbol, "BNBUSDT");
    expect_decimal(ticker.bid_price, 2535190000, 8);
    expect_decimal(ticker.ask_size, 4066000000, 8);
}

TEST_F(BinanceWSParserTest, DepthUpdate) {
    const auto update = parse_as<binance::DepthUpdate>(parser, R"({"e":"depthUpdate","E":123456789,"T":123456788,"s":"BTCUSDT",
        "U":157,"u":160,"pu":149,"b":[["0.0024","10"]],"a":[["0.0026","100"],["0.0027","0"]]})");
    EXPECT_EQ(update.event_time, 123456789ms);
    EXPECT_EQ(update.time, 123456788ms);
    EXPECT_EQ(update.first_update_id, 157u);
    EXPECT_EQ(update.final_update_id, 160u);
    EXPECT_EQ(update.previous_final_update_id, 149u);
    ASSERT_EQ(update.bids.size(), 1u);
    expect_decimal(update.bids[0].price, 24, 4);
    ASSERT_EQ(update.asks.size(), 2u);
    expect_decimal(update.asks[1].size, 0, 0);
}

TEST_F(BinanceWSParserTest, MarkPriceOfAPerpetualAndOfADatedFuture) {
    const auto perpetual = parse_as<binance::MarkPrice>(parser, R"({"e":"markPriceUpdate","E":1562305380000,"s":"BTCUSDT",
        "p":"11794.15000000","i":"11784.62659091","P":"11784.25641265","r":"0.00038167","T":1562306400000})");
    expect_decimal(perpetual.mark_price, 1179415000000, 8);
    expect_decimal(perpetual.funding_rate, 38167, 8);
    EXPECT_EQ(perpetual.next_funding_time, 1562306400000ms);

    const auto future = parse_as<binance::MarkPrice>(parser, R"({"e":"markPriceUpdate","E":1562305380000,"s":"BTCUSDT_261225",
        "p":"60100.1","i":"59900.0","P":"","r":"","T":0})");
    EXPECT_FALSE(future.funding_rate);
    EXPECT_FALSE(future.next_funding_time);
}

TEST_F(BinanceWSParserTest, ForceOrder) {
    const auto order = parse_as<binance::ForceOrder>(parser, R"({"e":"forceOrder","E":1568014460893,"o":{"s":"BTCUSDT","S":"SELL",
        "o":"LIMIT","f":"IOC","q":"0.014","p":"9910","ap":"9910","X":"FILLED","l":"0.014","z":"0.014","T":1568014460893}})");
    EXPECT_EQ(order.symbol, "BTCUSDT");
    EXPECT_EQ(order.side, binance::Side::Sell);
    expect_decimal(order.quantity, 14, 3);
    expect_decimal(order.price, 9910, 0);
    EXPECT_EQ(order.status, binance::OrderStatus::Filled);
    EXPECT_EQ(order.time, 1568014460893ms);
}

TEST_F(BinanceWSParserTest, Kline) {
    const auto update = parse_as<binance::KlineUpdate>(parser, R"({"e":"kline","E":1638747660000,"s":"BTCUSDT","k":{"t":1638747660000,
        "T":1638747719999,"s":"BTCUSDT","i":"1m","f":100,"L":200,"o":"0.0010","c":"0.0020","h":"0.0025","l":"0.0015","v":"1000",
        "n":100,"x":true,"q":"1.0000","V":"500","Q":"0.500","B":"123456"}})");
    EXPECT_EQ(update.symbol, "BTCUSDT");
    EXPECT_EQ(update.kline.start, 1638747660000ms);
    EXPECT_EQ(update.kline.end, 1638747719999ms);
    EXPECT_EQ(update.kline.interval, binance::KlineInterval::Minute1);
    expect_decimal(update.kline.high, 25, 4);
    expect_decimal(update.kline.volume, 1000, 0);
    EXPECT_EQ(update.kline.trades, 100u);
    EXPECT_TRUE(update.kline.closed);
}

TEST_F(BinanceWSParserTest, OrderTradeUpdateOfATrade) {
    const auto update = parse_as<binance::OrderUpdate>(parser, R"({"e":"ORDER_TRADE_UPDATE","E":1568879465651,"T":1568879465650,"o":{
        "s":"BTCUSDT","c":"scoof-1","S":"SELL","o":"LIMIT","f":"GTC","q":"0.002","p":"9910","ap":"9910","sp":"0","x":"TRADE",
        "X":"PARTIALLY_FILLED","i":8886774,"l":"0.001","z":"0.001","L":"9910","N":"USDT","n":"0.00198200","T":1568879465650,
        "t":1234,"b":"0","a":"9.91","m":true,"R":false,"wt":"CONTRACT_PRICE","ot":"LIMIT","ps":"BOTH","cp":false,"rp":"0.5",
        "pP":false,"si":0,"ss":0,"V":"EXPIRE_TAKER","pm":"NONE","gtd":0,"er":"0"}})");
    EXPECT_EQ(update.event_time, 1568879465651ms);
    EXPECT_EQ(update.symbol, "BTCUSDT");
    EXPECT_EQ(update.client_order_id, "scoof-1");
    EXPECT_EQ(update.side, binance::Side::Sell);
    EXPECT_EQ(update.order_type, binance::OrderType::Limit);
    EXPECT_EQ(update.time_in_force, binance::TimeInForce::Gtc);
    EXPECT_EQ(update.execution_type, binance::ExecutionType::Trade);
    EXPECT_EQ(update.status, binance::OrderStatus::PartiallyFilled);
    EXPECT_EQ(update.order_id, 8886774u);
    expect_decimal(update.last_filled_quantity, 1, 3);
    expect_decimal(update.last_filled_price, 9910, 0);
    EXPECT_EQ(update.commission_asset, "USDT");
    expect_decimal(update.commission, 198200, 8);
    EXPECT_EQ(update.trade_id, 1234u);
    EXPECT_TRUE(update.maker);
    EXPECT_EQ(update.position_side, binance::PositionSide::Both);
    expect_decimal(update.realized_profit, 5, 1);
}

TEST_F(BinanceWSParserTest, OrderTradeUpdateOfAnOrderNotYetTraded) {
    // No commission, nor an expiry reason, nor a time in force Binance adds later.
    const auto update = parse_as<binance::OrderUpdate>(parser, R"({"e":"ORDER_TRADE_UPDATE","E":1,"T":1,"o":{"s":"BTCUSDT","c":"x",
        "S":"BUY","o":"MARKET","f":"NEWTIF","q":"1","p":"0","ap":"0","sp":"0","x":"NEW","X":"NEW","i":1,"l":"0","z":"0","L":"0",
        "T":1,"t":0,"m":false,"R":true,"ps":"BOTH"}})");
    EXPECT_FALSE(update.time_in_force);
    EXPECT_TRUE(update.commission_asset.empty());
    EXPECT_FALSE(update.commission);
    EXPECT_EQ(update.trade_id, 0u);
    EXPECT_TRUE(update.reduce_only);
}

TEST_F(BinanceWSParserTest, AccountUpdate) {
    const auto update = parse_as<binance::AccountUpdate>(parser, R"({"e":"ACCOUNT_UPDATE","E":1564745798939,"T":1564745798938,"a":{
        "m":"ORDER","B":[{"a":"USDT","wb":"122624.12345678","cw":"100.12345678","bc":"50.12345678"}],
        "P":[{"s":"BTCUSDT","pa":"-0.003","ep":"7000.0","bep":"7001.0","cr":"200","up":"-1.5","mt":"isolated","iw":"0","ps":"BOTH"}]}})");
    EXPECT_EQ(update.reason, "ORDER");
    ASSERT_EQ(update.balances.size(), 1u);
    EXPECT_EQ(update.balances[0].asset, "USDT");
    expect_decimal(update.balances[0].wallet_balance, 12262412345678, 8);
    ASSERT_EQ(update.positions.size(), 1u);
    EXPECT_EQ(update.positions[0].symbol, "BTCUSDT");
    expect_decimal(update.positions[0].amount, -3, 3);
    expect_decimal(update.positions[0].entry_price, 70000, 1);
    EXPECT_EQ(update.positions[0].margin_type, "isolated");
}

TEST_F(BinanceWSParserTest, AccountUpdateOfFundingHasNoPositions) {
    const auto update = parse_as<binance::AccountUpdate>(parser, R"({"e":"ACCOUNT_UPDATE","E":1,"T":1,"a":{"m":"FUNDING_FEE",
        "B":[{"a":"USDT","wb":"100","cw":"100","bc":"0"}]}})");
    EXPECT_EQ(update.reason, "FUNDING_FEE");
    EXPECT_TRUE(update.positions.empty());
}

TEST_F(BinanceWSParserTest, ListenKeyExpiredAndOtherEvents) {
    const auto expired = parse_as<binance::ListenKeyExpired>(parser, R"({"e":"listenKeyExpired","E":1576653824250,"listenKey":"abc"})");
    EXPECT_EQ(expired.listen_key, "abc");

    const auto lite = parse_as<binance::OtherEvent>(parser, R"({"e":"TRADE_LITE","E":1,"T":1,"s":"BTCUSDT"})");
    EXPECT_EQ(lite.type, "TRADE_LITE");
}

TEST_F(BinanceWSParserTest, StreamResponses) {
    const auto ok = parse_as<binance::StreamResponse>(parser, R"({"result":null,"id":7})");
    EXPECT_EQ(ok.id, 7u);
    EXPECT_FALSE(ok.code);

    const auto refused = parse_as<binance::StreamResponse>(parser, R"({"error":{"code":2,"msg":"Invalid request: too many params"},"id":8})");
    EXPECT_EQ(refused.id, 8u);
    EXPECT_EQ(refused.code, 2);
    EXPECT_EQ(refused.msg, "Invalid request: too many params");

    const auto bare = parse_as<binance::StreamResponse>(parser, R"({"code":3,"msg":"Invalid JSON: expected value at line 1 column 1"})");
    EXPECT_FALSE(bare.id);
    EXPECT_EQ(bare.code, 3);
}

TEST_F(BinanceWSParserTest, ACombinedStreamsPushIsUnwrapped) {
    const auto trade = parse_as<binance::AggTrade>(parser, R"({"stream":"btcusdt@aggTrade","data":{"e":"aggTrade","E":1,"s":"BTCUSDT",
        "a":1,"p":"1.0","q":"2","f":1,"l":1,"T":1,"m":false}})");
    EXPECT_EQ(trade.symbol, "BTCUSDT");
}

TEST_F(BinanceWSParserTest, Errors) {
    EXPECT_EQ(parse_error(parser, "not json").errc, ParseErrc::invalid_json);
    EXPECT_EQ(parse_error(parser, R"({"e":"24hrTicker","E":1})").errc, ParseErrc::unknown_topic);
    EXPECT_EQ(parse_error(parser, R"({"x":1})").errc, ParseErrc::unknown_message);
    const auto missing = parse_error(parser, R"({"e":"aggTrade","E":1,"s":"BTCUSDT","a":1,"q":"1","f":1,"l":1,"T":1,"m":false})");
    EXPECT_EQ(missing.errc, ParseErrc::missing_field);
    EXPECT_EQ(missing.field, "p");
}
