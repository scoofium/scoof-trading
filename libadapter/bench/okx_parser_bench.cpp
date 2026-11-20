#include <benchmark/benchmark.h>

#include <cstdint>
#include <string>

#include "adapter/okx/protocol/parser/WSParser.h"

namespace {
    // A "books" update of `levels` levels a side, as OKX sends them.
    std::string book_update(const int levels) {
        std::string sides[2];
        for (int i = 0; i < levels; ++i) {
            const char* separator = i == 0 ? "" : ",";
            sides[0] += std::string(separator) + "[\"" + std::to_string(65001 + i) + ".1\",\"0." + std::to_string(100 + i) + "\",\"0\",\"3\"]";
            sides[1] += std::string(separator) + "[\"" + std::to_string(65000 - i) + ".9\",\"1." + std::to_string(200 + i) + "\",\"0\",\"5\"]";
        }
        return R"({"arg":{"channel":"books","instId":"BTC-USDT-SWAP"},"action":"update","data":[{"asks":[)" + sides[0]
            + R"(],"bids":[)" + sides[1] + R"(],"ts":"1597026383085","checksum":-855196043,"prevSeqId":123456,"seqId":123457}]})";
    }

    void parse_repeatedly(benchmark::State& state, const std::string& text) {
        scoof::okx::WSParser parser;
        for (auto _: state) {
            auto message = parser.parse(text);
            benchmark::DoNotOptimize(message);
        }
        state.SetBytesProcessed(static_cast<std::int64_t>(state.iterations()) * static_cast<std::int64_t>(text.size()));
    }

    void BM_OkxBookUpdate(benchmark::State& state) {
        parse_repeatedly(state, book_update(static_cast<int>(state.range(0))));
    }
    BENCHMARK(BM_OkxBookUpdate)->Arg(1)->Arg(10)->Arg(400);

    void BM_OkxTrade(benchmark::State& state) {
        parse_repeatedly(state, R"({"arg":{"channel":"trades","instId":"BTC-USDT"},"data":[{"instId":"BTC-USDT","tradeId":"130639474","px":"42219.9","sz":"0.12060306","side":"buy","ts":"1630048897897","count":"3","source":"0","seqId":1234}]})");
    }
    BENCHMARK(BM_OkxTrade);

    void BM_OkxTicker(benchmark::State& state) {
        parse_repeatedly(state, R"({"arg":{"channel":"tickers","instId":"BTC-USDT"},"data":[{"instType":"SPOT","instId":"BTC-USDT","last":"9999.99","lastSz":"0.1","askPx":"9999.99","askSz":"11","bidPx":"8888.88","bidSz":"5","open24h":"9000","high24h":"10000","low24h":"8888.88","volCcy24h":"2222","vol24h":"2222","sodUtc0":"2222","sodUtc8":"2222","ts":"1597026383085"}]})");
    }
    BENCHMARK(BM_OkxTicker);
}
