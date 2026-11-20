#include <benchmark/benchmark.h>

#include <string>

#include "adapter/bybit/protocol/parser/WSParser.h"

namespace {
    // An order book delta of `levels` levels a side, as Bybit sends for orderbook.200.
    std::string order_book_delta(const int levels) {
        std::string sides[2];
        for (int i = 0; i < levels; ++i) {
            const char* separator = i == 0 ? "" : ",";
            sides[0] += std::string(separator) + "[\"" + std::to_string(65000 - i) + ".50\",\"0." + std::to_string(100 + i) + "\"]";
            sides[1] += std::string(separator) + "[\"" + std::to_string(65001 + i) + ".00\",\"1." + std::to_string(200 + i) + "\"]";
        }
        return R"({"topic":"orderbook.200.BTCUSDT","type":"delta","ts":1687940967466,"data":{"s":"BTCUSDT","b":[)" + sides[0]
            + R"(],"a":[)" + sides[1] + R"(],"u":177400507,"seq":66544703342},"cts":1687940967464})";
    }

    void BM_ParseOrderBookDelta(benchmark::State& state) {
        const std::string json = order_book_delta(static_cast<int>(state.range(0)));
        scoof::bybit::WSParser parser;
        for (auto _: state) {
            auto message = parser.parse(json);
            benchmark::DoNotOptimize(message);
        }
        state.SetBytesProcessed(static_cast<std::int64_t>(state.iterations()) * static_cast<std::int64_t>(json.size()));
    }
    BENCHMARK(BM_ParseOrderBookDelta)->Arg(1)->Arg(10)->Arg(200);

    void BM_ParsePublicTrade(benchmark::State& state) {
        const std::string json = R"({"topic":"publicTrade.BTCUSDT","type":"snapshot","ts":1672304486868,"data":[{"T":1672304486865,"s":"BTCUSDT","S":"Buy","v":"0.001","p":"16578.50","L":"PlusTick","i":"20f43950-d8dd-5b31-9112-a178eb6023af","BT":false,"seq":1783284617}]})";
        scoof::bybit::WSParser parser;
        for (auto _: state) {
            auto message = parser.parse(json);
            benchmark::DoNotOptimize(message);
        }
    }
    BENCHMARK(BM_ParsePublicTrade);

    void parse_repeatedly(benchmark::State& state, const std::string& json) {
        scoof::bybit::WSParser parser;
        for (auto _: state) {
            auto message = parser.parse(json);
            benchmark::DoNotOptimize(message);
        }
    }

    void BM_ParseTicker(benchmark::State& state) {
        parse_repeatedly(state, R"({"topic":"tickers.BTCUSDT","type":"snapshot","data":{"symbol":"BTCUSDT","tickDirection":"PlusTick","price24hPcnt":"0.017103","lastPrice":"17216.00","prevPrice24h":"16926.50","highPrice24h":"17281.50","lowPrice24h":"16915.00","prevPrice1h":"17238.00","markPrice":"17217.33","indexPrice":"17227.36","openInterest":"68744.761","openInterestValue":"1183601235.91","turnover24h":"1570383121.943499","volume24h":"91705.276","nextFundingTime":"1673280000000","fundingRate":"-0.000212","bid1Price":"17215.50","bid1Size":"84.489","ask1Price":"17216.00","ask1Size":"83.020"},"cs":24987956059,"ts":1673272861686})");
    }
    BENCHMARK(BM_ParseTicker);

    void BM_ParseOrder(benchmark::State& state) {
        parse_repeatedly(state, R"({"id":"5923240c6880ab-c59f-420b-9adb-3639adc9dd90","topic":"order","creationTime":1672364262474,"data":[{"symbol":"ETH-30DEC22-1400-C","orderId":"5cf98598-39a7-459e-97bf-76ca765ee020","side":"Sell","orderType":"Market","cancelType":"UNKNOWN","price":"72.5","qty":"1","orderIv":"","timeInForce":"IOC","orderStatus":"Filled","orderLinkId":"","lastPriceOnCreated":"","reduceOnly":false,"leavesQty":"","leavesValue":"","cumExecQty":"1","cumExecValue":"75","avgPrice":"75","blockTradeId":"","positionIdx":0,"cumExecFee":"0.358635","closedPnl":"0","createdTime":"1672364262444","updatedTime":"1672364262457","rejectReason":"EC_NoError","stopOrderType":"","tpslMode":"","triggerPrice":"","takeProfit":"","stopLoss":"","category":"option","placeType":"price","smpType":"None"}]})");
    }
    BENCHMARK(BM_ParseOrder);
}
