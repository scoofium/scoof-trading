#include <benchmark/benchmark.h>

#include <string>

#include "bybit/parser/BybitParser.h"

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
        scoof::bybit::BybitParser parser;
        for (auto _: state) {
            auto message = parser.parse(json);
            benchmark::DoNotOptimize(message);
        }
        state.SetBytesProcessed(static_cast<std::int64_t>(state.iterations()) * static_cast<std::int64_t>(json.size()));
    }
    BENCHMARK(BM_ParseOrderBookDelta)->Arg(1)->Arg(10)->Arg(200);

    void BM_ParsePublicTrade(benchmark::State& state) {
        const std::string json = R"({"topic":"publicTrade.BTCUSDT","type":"snapshot","ts":1672304486868,"data":[{"T":1672304486865,"s":"BTCUSDT","S":"Buy","v":"0.001","p":"16578.50","L":"PlusTick","i":"20f43950-d8dd-5b31-9112-a178eb6023af","BT":false,"seq":1783284617}]})";
        scoof::bybit::BybitParser parser;
        for (auto _: state) {
            auto message = parser.parse(json);
            benchmark::DoNotOptimize(message);
        }
    }
    BENCHMARK(BM_ParsePublicTrade);
}
