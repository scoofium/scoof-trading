#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

#include "adapter/okx/protocol/Endpoints.h"
#include "adapter/okx/protocol/parser/RestParser.h"
#include "support/protocol_test_utils.h"

namespace {
    namespace okx = scoof::okx;
    using namespace std::chrono_literals;
    using okx::ParseErrc;
    using okx::ParseError;
    using scoof::protocol::Decimal;
    using scoof::protocol::test::expect_decimal;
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

TEST_F(OkxRestParserTest, AnInstrumentNotTradingYetHasNoSizes) {
    // As OKX lists a spot pair before it opens: its sizes empty, which does not fail the list.
    const auto response = parser.instruments(R"({"code":"0","msg":"","data":[{"alias":"","auctionEndTime":"","baseCcy":"XUSO",
        "category":"1","ctMult":"","ctType":"","ctVal":"","ctValCcy":"","expTime":"","instFamily":"","instId":"XUSO-USDT","instType":"SPOT",
        "lever":"","listTime":"1792053000000","lotSz":"","maxIcebergSz":"","maxLmtAmt":"","maxLmtSz":"","maxMktAmt":"","maxMktSz":"",
        "maxStopSz":"","maxTriggerSz":"","maxTwapSz":"","minSz":"","optType":"","quoteCcy":"USDT","ruleType":"","settleCcy":"",
        "state":"preopen","stk":"","tickSz":"","uly":""}]})");
    ASSERT_TRUE(response) << to_string(response.error().errc) << " at '" << response.error().field << "'";
    ASSERT_EQ(response->data.size(), 1u);
    EXPECT_EQ(response->data[0].tick_size.raw(), 0);
    EXPECT_EQ(response->data[0].lot_size.raw(), 0);
    EXPECT_EQ(response->data[0].min_size.raw(), 0);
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

TEST_F(OkxRestParserTest, CandlesAreNewestFirst) {
    const auto response = parser.candles(R"({"code":"0","msg":"","data":[
        ["1597026383085","3.721","3.743","3.677","3.708","8422410","22698348.04828491","12698348.04828491","1"],
        ["1597026323085","3.731","3.799","3.494","3.72","24912403","67632347.24399722","37632347.24399722","1"]]})");
    ASSERT_TRUE(response) << to_string(response.error().errc) << " at '" << response.error().field << "'";
    ASSERT_TRUE(response->ok());
    ASSERT_EQ(response->data.size(), 2u);
    EXPECT_EQ(response->data[0].start, 1597026383085ms);
    expect_decimal(response->data[0].close, 3708, 3);
    EXPECT_TRUE(response->data[0].confirm);
    EXPECT_EQ(response->data[1].start, 1597026323085ms);
}

TEST_F(OkxRestParserTest, TradesAreSingleTrades) {
    // Fields in the REST API's order, which is not the channel's.
    const auto response = parser.trades(R"({"code":"0","msg":"","data":[
        {"instId":"BTC-USDT","side":"sell","sz":"0.00001","px":"29963.2","source":"0","tradeId":"242720720","ts":"1654161646974"},
        {"instId":"BTC-USDT","side":"buy","sz":"0.5","px":"29963.1","source":"0","tradeId":"242720719","ts":"1654161641568"}]})");
    ASSERT_TRUE(response) << to_string(response.error().errc) << " at '" << response.error().field << "'";
    ASSERT_EQ(response->data.size(), 2u);
    const auto& trade = response->data[0];
    EXPECT_EQ(trade.inst_id, "BTC-USDT");
    EXPECT_EQ(trade.trade_id, "242720720");
    EXPECT_EQ(trade.side, okx::Side::Sell);
    expect_decimal(trade.size, 1, 5);
    expect_decimal(trade.price, 299632, 1);
    EXPECT_EQ(trade.ts, 1654161646974ms);
    EXPECT_EQ(trade.count, 1u);
}

TEST_F(OkxRestParserTest, FundingBillsSayWhatTheBalanceChangedBy) {
    // As OKX documents a bill, with its balance to more digits than a Decimal holds.
    const auto response = parser.bills(R"({"code":"0","msg":"","data":[
        {"bal":"8694.2179403378290202","balChg":"-0.0219338232210000","billId":"623950854533513219","ccy":"USDT","clOrdId":"",
         "execType":"","fee":"0","fillFwdPx":"","fillIdxPx":"","fillMarkPx":"","fillMarkVol":"","fillPxUsd":"","fillPxVol":"",
         "fillTime":"1695033476166","from":"","instId":"BTC-USDT-SWAP","instType":"SWAP","interest":"0","mgnMode":"cross","notes":"",
         "ordId":"","pnl":"-0.0219338232210000","posBal":"0","posBalChg":"0","px":"","subType":"173","sz":"0.31","tag":"","to":"",
         "tradeId":"","ts":"1695033476167","type":"8"}]})");
    ASSERT_TRUE(response) << to_string(response.error().errc) << " at '" << response.error().field << "'";
    ASSERT_EQ(response->data.size(), 1u);
    const auto& bill = response->data[0];
    expect_decimal(bill.bal_chg, -219338232210000, 16);
    EXPECT_EQ(bill.bill_id, "623950854533513219");
    EXPECT_EQ(bill.ccy, "USDT");
    EXPECT_EQ(bill.inst_id, "BTC-USDT-SWAP");
    EXPECT_EQ(bill.inst_type, "SWAP");
    EXPECT_FALSE(bill.px);
    EXPECT_EQ(bill.sub_type, okx::FUNDING_PAID_SUB_TYPE);
    expect_decimal(bill.sz, 31, 2);
    EXPECT_EQ(bill.ts, 1695033476167ms);
    EXPECT_EQ(bill.type, okx::FUNDING_BILL_TYPE);
}

TEST_F(OkxRestParserTest, ARejectedHistoryRequestHasNoData) {
    const auto response = parser.candles(R"({"code":"51001","msg":"Instrument ID does not exist","data":[]})");
    ASSERT_TRUE(response);
    EXPECT_FALSE(response->ok());
    EXPECT_EQ(response->msg, "Instrument ID does not exist");
    EXPECT_TRUE(response->data.empty());
}

TEST_F(OkxRestParserTest, OrderAcksSayPerOrderWhetherItWasTaken) {
    const auto placed = parser.order_acks(R"({"code":"0","msg":"","data":[{"clOrdId":"abc1","ordId":"312269865356374016","sCode":"0","sMsg":"Order placed",)"
                                          R"("tag":"","ts":"1695190491421"}],"inTime":"1695190491421339","outTime":"1695190491423240"})");
    ASSERT_TRUE(placed) << to_string(placed.error().errc) << " at '" << placed.error().field << "'";
    ASSERT_TRUE(placed->ok());
    ASSERT_EQ(placed->data.size(), 1u);
    EXPECT_TRUE(placed->data[0].ok());
    EXPECT_EQ(placed->data[0].cl_ord_id, "abc1");
    EXPECT_EQ(placed->data[0].ord_id, "312269865356374016");
    EXPECT_EQ(placed->data[0].ts, 1695190491421ms);

    // An amend's answer has its reqId.
    const auto amended = parser.order_acks(R"({"code":"0","msg":"","data":[{"clOrdId":"abc1","ordId":"1","reqId":"r1","sCode":"0","sMsg":"","ts":"1"}]})");
    ASSERT_TRUE(amended);
    EXPECT_EQ(amended->data.at(0).req_id, "r1");
}

TEST_F(OkxRestParserTest, AFailedOrderKeepsItsReason) {
    // OKX answers code 1, and says in the order's answer why.
    const auto response = parser.order_acks(R"({"code":"1","msg":"All operations failed","data":[{"clOrdId":"abc1","ordId":"","sCode":"51008",)"
                                            R"("sMsg":"Order failed. Insufficient USDT balance in account.","tag":"","ts":"1695190491421"}]})");
    ASSERT_TRUE(response);
    EXPECT_FALSE(response->ok());
    ASSERT_EQ(response->data.size(), 1u);
    EXPECT_FALSE(response->data[0].ok());
    EXPECT_EQ(response->data[0].s_code, 51008);
    EXPECT_EQ(response->data[0].s_msg, "Order failed. Insufficient USDT balance in account.");
    EXPECT_TRUE(response->data[0].ord_id.empty());

    // Refused as a whole, as for a bad key: no data, or none at all.
    const auto refused = parser.order_acks(R"({"code":"50111","msg":"Invalid OK-ACCESS-KEY","data":[]})");
    ASSERT_TRUE(refused);
    EXPECT_EQ(refused->code, 50111);
    EXPECT_TRUE(refused->data.empty());
    const auto bare = parser.order_acks(R"({"code":"50113","msg":"Invalid Sign"})");
    ASSERT_TRUE(bare);
    EXPECT_EQ(bare->msg, "Invalid Sign");
}
