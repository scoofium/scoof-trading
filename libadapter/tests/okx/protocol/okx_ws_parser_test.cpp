#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

#include "adapter/okx/protocol/parser/WSParser.h"
#include "support/protocol_test_utils.h"

namespace {
    namespace okx = scoof::okx;
    using namespace std::chrono_literals;
    using okx::ParseErrc;
    using okx::ParseError;
    using scoof::protocol::Decimal;
    using scoof::protocol::test::expect_decimal;
    using scoof::protocol::test::parse_as;
    using scoof::protocol::test::parse_error;
}

class OkxParserTest: public testing::Test {
protected:
    okx::WSParser parser;
};

// Events

TEST_F(OkxParserTest, PongIsText) {
    const auto result = parser.parse("pong");
    ASSERT_TRUE(result);
    EXPECT_TRUE(std::holds_alternative<okx::Pong>(*result));
}

TEST_F(OkxParserTest, SubscribeEventNamesTheChannel) {
    const auto event = parse_as<okx::Event>(parser,
        R"({"id":"1512","event":"subscribe","arg":{"channel":"tickers","instId":"BTC-USDT"},"connId":"accb8e21"})");
    EXPECT_EQ(event.event, okx::EventType::Subscribe);
    EXPECT_TRUE(event.ok());
    EXPECT_EQ(event.id, "1512");
    EXPECT_EQ(event.conn_id, "accb8e21");
    ASSERT_TRUE(event.arg);
    EXPECT_EQ(event.arg->channel, "tickers");
    EXPECT_EQ(event.arg->inst_id, "BTC-USDT");
}

TEST_F(OkxParserTest, ErrorEventHasCodeAndMessage) {
    const auto event = parse_as<okx::Event>(parser,
        R"({"id":"1512","event":"error","code":"60012","msg":"Invalid request: {\"op\": \"subscribe\", \"argss\":[]}","connId":"a4d3ae55"})");
    EXPECT_EQ(event.event, okx::EventType::Error);
    EXPECT_FALSE(event.ok());
    EXPECT_EQ(event.code, 60012);
    EXPECT_EQ(event.msg, R"(Invalid request: {"op": "subscribe", "argss":[]})");
}

TEST_F(OkxParserTest, LoginAndNoticeEvents) {
    const auto login = parse_as<okx::Event>(parser, R"({"event":"login","code":"0","msg":"","connId":"a4d3ae55"})");
    EXPECT_EQ(login.event, okx::EventType::Login);
    EXPECT_TRUE(login.ok());

    const auto notice = parse_as<okx::Event>(parser,
        R"({"event":"notice","code":"64008","msg":"The connection will soon be closed for a service upgrade. Please reconnect.","connId":"a4d3ae55"})");
    EXPECT_EQ(notice.event, okx::EventType::Notice);
    EXPECT_EQ(notice.code, 64008);

    const auto count = parse_as<okx::Event>(parser, R"({"event":"channel-conn-count","channel":"orders","connCount":"2","connId":"abcd1234"})");
    EXPECT_EQ(count.event, okx::EventType::ChannelConnCount);
    EXPECT_EQ(count.channel, "orders");
    EXPECT_EQ(count.conn_count, 2u);
}

// Public channels

TEST_F(OkxParserTest, Tickers) {
    const auto update = parse_as<okx::TickerUpdate>(parser, R"({"arg":{"channel":"tickers","instId":"BTC-USDT"},
        "data":[{"instType":"SPOT","instId":"BTC-USDT","last":"9999.99","lastSz":"0.1","askPx":"9999.99","askSz":"11",
                 "bidPx":"8888.88","bidSz":"5","open24h":"9000","high24h":"10000","low24h":"8888.88","volCcy24h":"2222",
                 "vol24h":"2222","sodUtc0":"2222","sodUtc8":"2222","ts":"1597026383085"}]})");
    EXPECT_EQ(update.arg.channel, "tickers");
    ASSERT_EQ(update.data.size(), 1u);
    const auto& ticker = update.data[0];
    EXPECT_EQ(ticker.inst_type, okx::InstType::Spot);
    EXPECT_EQ(ticker.inst_id, "BTC-USDT");
    expect_decimal(ticker.last_price, 999999, 2);
    expect_decimal(ticker.ask_size, 11, 0);
    expect_decimal(ticker.bid_price, 888888, 2);
    EXPECT_EQ(ticker.ts, 1597026383085ms);
}

TEST_F(OkxParserTest, TickerWithoutBidsHasNoBid) {
    const auto update = parse_as<okx::TickerUpdate>(parser, R"({"arg":{"channel":"tickers","instId":"X-USDT"},
        "data":[{"instType":"SPOT","instId":"X-USDT","last":"1","lastSz":"1","askPx":"1.1","askSz":"2","bidPx":"","bidSz":"",
                 "open24h":"1","high24h":"1","low24h":"1","volCcy24h":"0","vol24h":"0","ts":"1"}]})");
    ASSERT_EQ(update.data.size(), 1u);
    EXPECT_FALSE(update.data[0].bid_price);
    EXPECT_FALSE(update.data[0].bid_size);
}

TEST_F(OkxParserTest, FundingRates) {
    // As OKX documents it: the rate to 16 decimals, the next rate empty under its current formula.
    const auto update = parse_as<okx::FundingRateUpdate>(parser, R"({"arg":{"channel":"funding-rate","instId":"BTC-USD-SWAP"},
        "data":[{"formulaType":"noRate","fundingRate":"0.0001875391284828","fundingTime":"1700726400000","impactValue":"",
                 "instId":"BTC-USD-SWAP","instType":"SWAP","interestRate":"","maxFundingRate":"0.00375","method":"current_period",
                 "minFundingRate":"-0.00375","nextFundingRate":"","nextFundingTime":"1700755200000","premium":"0.0001233824646391",
                 "settFundingRate":"0.0001699799259033","settState":"settled","ts":"1700724675402"}]})");
    EXPECT_EQ(update.arg.channel, "funding-rate");
    ASSERT_EQ(update.data.size(), 1u);
    const auto& funding = update.data[0];
    EXPECT_EQ(funding.inst_id, "BTC-USD-SWAP");
    EXPECT_EQ(funding.inst_type, okx::InstType::Swap);
    expect_decimal(funding.funding_rate, 1875391284828, 16);
    EXPECT_EQ(funding.funding_time, 1700726400000ms);
    expect_decimal(funding.max_funding_rate, 375, 5);
    expect_decimal(funding.min_funding_rate, -375, 5);
    EXPECT_FALSE(funding.next_funding_rate);
    EXPECT_EQ(funding.next_funding_time, 1700755200000ms);
    EXPECT_EQ(funding.ts, 1700724675402ms);
}

TEST_F(OkxParserTest, LiquidationOrders) {
    // As OKX pushed them: of a swap in long/short mode, its size in contracts, and in one-way mode.
    const auto update = parse_as<okx::LiquidationUpdate>(parser, R"({"arg":{"channel":"liquidation-orders","instType":"SWAP"},
        "data":[{"details":[{"bkLoss":"0","bkPx":"0.003733","ccy":"","posSide":"long","side":"sell","sz":"6039","ts":"1794063550737"},
                            {"bkLoss":"1.5","bkPx":"0.0038","ccy":"","posSide":"net","side":"buy","sz":"2","ts":"1794063550800"}],
                 "instFamily":"PUMP-USDT","instId":"PUMP-USDT-SWAP","instType":"SWAP","uly":"PUMP-USDT"}]})");
    EXPECT_EQ(update.arg.channel, "liquidation-orders");
    EXPECT_EQ(update.arg.inst_type, "SWAP");
    ASSERT_EQ(update.data.size(), 1u);
    const auto& order = update.data[0];
    EXPECT_EQ(order.inst_id, "PUMP-USDT-SWAP");
    EXPECT_EQ(order.inst_type, okx::InstType::Swap);
    EXPECT_EQ(order.inst_family, "PUMP-USDT");
    ASSERT_EQ(order.details.size(), 2u);

    const auto& first = order.details[0];
    expect_decimal(first.bk_px, 3733, 6);
    EXPECT_EQ(first.pos_side, okx::PositionSide::Long);
    EXPECT_EQ(first.side, okx::Side::Sell);
    expect_decimal(first.sz, 6039, 0);
    EXPECT_EQ(first.ts, 1794063550737ms);
    EXPECT_EQ(order.details[1].pos_side, okx::PositionSide::Net);
    EXPECT_EQ(order.details[1].side, okx::Side::Buy);
}

TEST_F(OkxParserTest, AMarginLiquidationMayLeaveItsSidesAndPriceEmpty) {
    // As OKX pushed it: of margin, a loss to 16 decimals, rounded, and no side or price.
    const auto update = parse_as<okx::LiquidationUpdate>(parser, R"({"arg":{"channel":"liquidation-orders","instType":"MARGIN"},
        "data":[{"details":[{"bkLoss":"-1.4640019240075755","bkPx":"","ccy":"USDT","dealAmount":"8.9573","posSide":"","side":"",
                             "sz":"10.4213019240075755","ts":"1794063555000"}],"instId":"PUMP-USDT","instType":"MARGIN","uly":""}]})");
    ASSERT_EQ(update.data.size(), 1u);
    ASSERT_EQ(update.data[0].details.size(), 1u);
    const auto& detail = update.data[0].details[0];
    EXPECT_FALSE(detail.bk_px);
    EXPECT_FALSE(detail.pos_side);
    EXPECT_FALSE(detail.side);
    EXPECT_TRUE(detail.bk_loss);
    EXPECT_EQ(detail.ccy, "USDT");
    EXPECT_TRUE(update.data[0].inst_family.empty());
}

TEST_F(OkxParserTest, Trades) {
    const auto update = parse_as<okx::TradeUpdate>(parser, R"({"arg":{"channel":"trades","instId":"BTC-USDT"},
        "data":[{"instId":"BTC-USDT","tradeId":"130639474","px":"42219.9","sz":"0.12060306","side":"buy","ts":"1630048897897",
                 "count":"3","source":"0","seqId":1234}]})");
    ASSERT_EQ(update.data.size(), 1u);
    const auto& trade = update.data[0];
    EXPECT_EQ(trade.trade_id, "130639474");
    expect_decimal(trade.price, 422199, 1);
    expect_decimal(trade.size, 12060306, 8);
    EXPECT_EQ(trade.side, okx::Side::Buy);
    EXPECT_EQ(trade.ts, 1630048897897ms);
    EXPECT_EQ(trade.count, 3u);
}

TEST_F(OkxParserTest, UnmergedTradesHaveACountOfOne) {
    const auto update = parse_as<okx::TradeUpdate>(parser, R"({"arg":{"channel":"trades-all","instId":"BTC-USDT"},
        "data":[{"instId":"BTC-USDT","tradeId":"1","px":"1","sz":"1","side":"sell","source":"0","ts":"1"}]})");
    ASSERT_EQ(update.data.size(), 1u);
    EXPECT_EQ(update.data[0].side, okx::Side::Sell);
    EXPECT_EQ(update.data[0].count, 1u);
}

TEST_F(OkxParserTest, BookSnapshot) {
    const auto update = parse_as<okx::BookUpdate>(parser, R"({"arg":{"channel":"books","instId":"BTC-USDT"},"action":"snapshot",
        "data":[{"asks":[["8476.98","415","0","13"],["8477","7","0","2"]],"bids":[["8476","256","0","12"],["8475.55","101","0","1"]],
                 "ts":"1597026383085","checksum":-855196043,"prevSeqId":-1,"seqId":123456}]})");
    EXPECT_EQ(update.action, okx::BookAction::Snapshot);
    ASSERT_EQ(update.data.size(), 1u);
    const auto& book = update.data[0];
    ASSERT_EQ(book.asks.size(), 2u);
    expect_decimal(book.asks[0].price, 847698, 2);
    expect_decimal(book.asks[0].size, 415, 0);
    EXPECT_EQ(book.asks[0].orders, 13u);
    ASSERT_EQ(book.bids.size(), 2u);
    expect_decimal(book.bids[1].price, 847555, 2);
    EXPECT_EQ(book.ts, 1597026383085ms);
    EXPECT_EQ(book.checksum, -855196043);
    EXPECT_EQ(book.prev_seq_id, -1);
    EXPECT_EQ(book.seq_id, 123456);
}

TEST_F(OkxParserTest, BookUpdateRemovesLevelsOfZero) {
    const auto update = parse_as<okx::BookUpdate>(parser, R"({"arg":{"channel":"books","instId":"BTC-USDT"},"action":"update",
        "data":[{"asks":[["8476.98","0","0","0"]],"bids":[],"ts":"1597026383086","checksum":123,"prevSeqId":123456,"seqId":123457}]})");
    EXPECT_EQ(update.action, okx::BookAction::Update);
    ASSERT_EQ(update.data.size(), 1u);
    ASSERT_EQ(update.data[0].asks.size(), 1u);
    expect_decimal(update.data[0].asks[0].size, 0, 0);
    EXPECT_TRUE(update.data[0].bids.empty());
    EXPECT_EQ(update.data[0].prev_seq_id, 123456);
}

TEST_F(OkxParserTest, Books5AndBboAreSnapshotsWithoutChecksum) {
    const auto books5 = parse_as<okx::BookUpdate>(parser, R"({"arg":{"channel":"books5","instId":"BCH-USDT-SWAP"},
        "data":[{"asks":[["111.06","55154","0","2"]],"bids":[["111.05","57745","0","2"]],"instId":"BCH-USDT-SWAP","ts":"1670324386802","seqId":363996337}]})");
    EXPECT_EQ(books5.action, okx::BookAction::Snapshot);
    ASSERT_EQ(books5.data.size(), 1u);
    EXPECT_FALSE(books5.data[0].checksum);
    EXPECT_EQ(books5.data[0].seq_id, 363996337);

    const auto bbo = parse_as<okx::BookUpdate>(parser, R"({"arg":{"channel":"bbo-tbt","instId":"BCH-USDT-SWAP"},
        "data":[{"asks":[["111.06","55154","0","2"]],"bids":[["111.05","57745","0","2"]],"ts":"1670324386802","seqId":363996337}]})");
    EXPECT_EQ(bbo.arg.channel, "bbo-tbt");
    ASSERT_EQ(bbo.data.size(), 1u);
    expect_decimal(bbo.data[0].bids[0].price, 11105, 2);
}

TEST_F(OkxParserTest, Candles) {
    const auto update = parse_as<okx::CandleUpdate>(parser, R"({"arg":{"channel":"candle1D","instId":"BTC-USDT"},
        "data":[["1597026383085","8533.02","8553.74","8527.17","8548.26","45247","529.5858061","5.21","0"]]})");
    EXPECT_EQ(update.bar, "1D");
    ASSERT_EQ(update.data.size(), 1u);
    const auto& candle = update.data[0];
    EXPECT_EQ(candle.start, 1597026383085ms);
    expect_decimal(candle.open, 853302, 2);
    expect_decimal(candle.high, 855374, 2);
    expect_decimal(candle.low, 852717, 2);
    expect_decimal(candle.close, 854826, 2);
    expect_decimal(candle.volume, 45247, 0);
    expect_decimal(candle.volume_ccy, 5295858061, 7);
    expect_decimal(candle.volume_ccy_quote, 521, 2);
    EXPECT_FALSE(candle.confirm);
}

// Private channels

TEST_F(OkxParserTest, OrderWithAFill) {
    const auto update = parse_as<okx::OrderUpdate>(parser, R"({"arg":{"channel":"orders","instType":"SPOT","instId":"BTC-USDT","uid":"614488474791936"},
        "data":[{"instType":"SPOT","instId":"BTC-USDT","tgtCcy":"","ccy":"","ordId":"312269865356374016","clOrdId":"b1","tag":"",
                 "px":"999","sz":"3","notionalUsd":"","ordType":"limit","side":"buy","posSide":"","tdMode":"cash",
                 "fillPx":"999","tradeId":"5","fillSz":"1","fillPnl":"0","fillTime":"1597026383085","fillFee":"-0.001",
                 "fillFeeCcy":"BTC","execType":"M","accFillSz":"1","fillNotionalUsd":"","avgPx":"999","state":"partially_filled",
                 "lever":"","feeCcy":"BTC","fee":"-0.001","rebateCcy":"BTC","rebate":"0","pnl":"0","source":"","category":"normal",
                 "uTime":"1597026383085","cTime":"1597026383000","reqId":"","amendResult":"","reduceOnly":"false","code":"0","msg":""}]})");
    EXPECT_EQ(update.arg.uid, "614488474791936");
    ASSERT_EQ(update.data.size(), 1u);
    const auto& order = update.data[0];
    EXPECT_EQ(order.ord_id, "312269865356374016");
    EXPECT_EQ(order.cl_ord_id, "b1");
    expect_decimal(order.price, 999, 0);
    expect_decimal(order.size, 3, 0);
    EXPECT_EQ(order.ord_type, okx::OrderType::Limit);
    EXPECT_EQ(order.side, okx::Side::Buy);
    EXPECT_FALSE(order.pos_side); // "" for spot
    EXPECT_EQ(order.td_mode, okx::TradeMode::Cash);
    EXPECT_EQ(order.state, okx::OrderState::PartiallyFilled);
    EXPECT_EQ(order.trade_id, "5");
    expect_decimal(order.fill_size, 1, 0);
    expect_decimal(order.fill_fee, -1, 3);
    EXPECT_EQ(order.fill_time, 1597026383085ms);
    EXPECT_EQ(order.exec_type, "M");
    expect_decimal(order.acc_fill_size, 1, 0);
    EXPECT_FALSE(order.leverage);
    EXPECT_FALSE(order.reduce_only);
    EXPECT_EQ(order.created_time, 1597026383000ms);
}

TEST_F(OkxParserTest, MarketOrderHasNoPrice) {
    const auto update = parse_as<okx::OrderUpdate>(parser, R"({"arg":{"channel":"orders","instType":"ANY"},
        "data":[{"instType":"SWAP","instId":"BTC-USDT-SWAP","ordId":"1","clOrdId":"","px":"","sz":"2","ordType":"market","side":"sell",
                 "posSide":"net","tdMode":"cross","fillPx":"","tradeId":"","fillSz":"0","fillTime":"","fillFee":"0","fillFeeCcy":"",
                 "execType":"","accFillSz":"0","avgPx":"","state":"live","lever":"10","feeCcy":"USDT","fee":"0","pnl":"0",
                 "uTime":"2","cTime":"1","reduceOnly":"true"}]})");
    ASSERT_EQ(update.data.size(), 1u);
    const auto& order = update.data[0];
    EXPECT_FALSE(order.price);
    EXPECT_FALSE(order.avg_price);
    EXPECT_FALSE(order.fill_time);
    EXPECT_EQ(order.pos_side, okx::PositionSide::Net);
    expect_decimal(order.leverage, 10, 0);
    EXPECT_TRUE(order.reduce_only);
}

TEST_F(OkxParserTest, Account) {
    const auto update = parse_as<okx::AccountUpdate>(parser, R"({"arg":{"channel":"account","uid":"44705892343619584"},
        "data":[{"uTime":"1614846244194","totalEq":"91884.8502560037982063","isoEq":"0","adjEq":"91884.8502560037982063",
                 "ordFroz":"0","imr":"0","mmr":"0","borrowFroz":"","notionalUsd":"0","mgnRatio":"100000","upl":"",
                 "details":[{"availBal":"","availEq":"1","borrowFroz":"","cashBal":"1","ccy":"BTC","coinUsdPrice":"60000",
                             "crossLiab":"0","disEq":"60000","eq":"1","eqUsd":"60000","fixedBal":"0","frozenBal":"0","imr":"0",
                             "interest":"0","isoEq":"0","isoLiab":"0","isoUpl":"0","liab":"0","maxLoan":"","mgnRatio":"",
                             "mmr":"0","notionalLever":"0","ordFrozen":"0","spotInUseAmt":"","stgyEq":"0","twap":"0",
                             "uTime":"1614846244194","upl":"0","uplLiab":"0"}]}]})");
    ASSERT_EQ(update.data.size(), 1u);
    const auto& account = update.data[0];
    EXPECT_EQ(account.updated_time, 1614846244194ms);
    expect_decimal(account.total_equity, 918848502560037982, 13); // 20 digits, rounded to the 18 a Decimal holds
    ASSERT_EQ(account.details.size(), 1u);
    const auto& btc = account.details[0];
    EXPECT_EQ(btc.ccy, "BTC");
    expect_decimal(btc.equity, 1, 0);
    expect_decimal(btc.equity_usd, 60000, 0);
    EXPECT_FALSE(btc.available_balance);
}

TEST_F(OkxParserTest, Position) {
    const auto update = parse_as<okx::PositionUpdate>(parser, R"({"arg":{"channel":"positions","instType":"ANY","uid":"77982378738415879"},
        "data":[{"adl":"1","availPos":"1","avgPx":"2566.31","cTime":"1619507758793","ccy":"ETH","imr":"","instId":"ETH-USD-210430",
                 "instType":"FUTURES","interest":"0","last":"2566.22","lever":"10","liab":"","liqPx":"2352.8496681818233",
                 "markPx":"2353.849","margin":"0.0003896645377994","mgnMode":"isolated","mgnRatio":"11.731726509588816",
                 "mmr":"0.0000311811092368","notionalUsd":"2276.2546609009605","pos":"-1","posCcy":"","posId":"307173036051017730",
                 "posSide":"net","uTime":"1619507761462","upl":"-0.0000009932766034","uplRatio":"-0.0025490556801078"}]})");
    ASSERT_EQ(update.data.size(), 1u);
    const auto& position = update.data[0];
    EXPECT_EQ(position.inst_type, okx::InstType::Futures);
    EXPECT_EQ(position.inst_id, "ETH-USD-210430");
    EXPECT_EQ(position.margin_mode, okx::MarginMode::Isolated);
    EXPECT_EQ(position.pos_side, okx::PositionSide::Net);
    expect_decimal(position.pos, -1, 0);
    expect_decimal(position.avg_price, 256631, 2);
    EXPECT_FALSE(position.imr);
    EXPECT_EQ(position.updated_time, 1619507761462ms);
}

// Failures

TEST_F(OkxParserTest, InvalidJson) {
    EXPECT_EQ(parse_error(parser, "{not json"), (ParseError{ParseErrc::invalid_json, ""}));
    EXPECT_EQ(parse_error(parser, "[1]"), (ParseError{ParseErrc::invalid_json, ""}));
    EXPECT_EQ(parse_error(parser, "ping"), (ParseError{ParseErrc::invalid_json, ""})); // only "pong" is text
}

TEST_F(OkxParserTest, NeitherEventNorPushIsUnknown) {
    EXPECT_EQ(parse_error(parser, R"({"data":[]})"), (ParseError{ParseErrc::unknown_message, ""}));
}

TEST_F(OkxParserTest, UnreadChannelIsUnknown) {
    EXPECT_EQ(parse_error(parser, R"({"arg":{"channel":"opt-summary","instFamily":"BTC-USD"},"data":[]})"),
              (ParseError{ParseErrc::unknown_topic, "channel"}));
    EXPECT_EQ(parse_error(parser, R"({"arg":{"channel":"candle"},"data":[]})"), (ParseError{ParseErrc::invalid_field, "channel"}));
}

TEST_F(OkxParserTest, MissingAndInvalidFieldsAreNamed) {
    EXPECT_EQ(parse_error(parser, R"({"arg":{"channel":"trades","instId":"X"},"data":[{"instId":"X","tradeId":"1","px":"1","sz":"1","side":"buy"}]})"),
              (ParseError{ParseErrc::missing_field, "ts"}));
    EXPECT_EQ(parse_error(parser, R"({"arg":{"channel":"trades","instId":"X"},"data":[{"instId":"X","tradeId":"1","px":"1","sz":"1","side":"up","ts":"1"}]})"),
              (ParseError{ParseErrc::invalid_field, "side"}));
    EXPECT_EQ(parse_error(parser, R"({"arg":{"channel":"books","instId":"X"},"action":"snapshot","data":[{"asks":[["abc","1","0","1"]],"bids":[],"ts":"1"}]})"),
              (ParseError{ParseErrc::invalid_field, "asks"}));
    EXPECT_EQ(parse_error(parser, R"({"arg":{"channel":"candle1m","instId":"X"},"data":[["1","1","1","1","1","1","1","1","maybe"]]})"),
              (ParseError{ParseErrc::invalid_field, "data"}));
    EXPECT_EQ(parse_error(parser, R"({"event":"subscribed"})"), (ParseError{ParseErrc::invalid_field, "event"}));
    EXPECT_EQ(parse_error(parser, R"({"arg":{"instId":"X"},"data":[]})"), (ParseError{ParseErrc::missing_field, "channel"}));
}

TEST_F(OkxParserTest, ParserIsReusedAcrossFramesOfAnySize) {
    std::string asks;
    for (int i = 0; i < 400; ++i) {
        asks += (i == 0 ? "" : ",") + std::string(R"(["100.5","1","0","1"])");
    }
    const auto big = parse_as<okx::BookUpdate>(parser,
        R"({"arg":{"channel":"books","instId":"X"},"action":"snapshot","data":[{"asks":[)" + asks + R"(],"bids":[],"ts":"1"}]})");
    ASSERT_EQ(big.data.size(), 1u);
    EXPECT_EQ(big.data[0].asks.size(), 400u);

    const auto small = parse_as<okx::Event>(parser, R"({"event":"login","code":"0","msg":"","connId":"x"})");
    EXPECT_TRUE(small.ok());
    EXPECT_TRUE(std::holds_alternative<okx::Pong>(*parser.parse("pong")));
}
