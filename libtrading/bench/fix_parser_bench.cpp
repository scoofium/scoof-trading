#include <benchmark/benchmark.h>

#include <cstdint>
#include <string>

#include "fix/MessageView.h"
#include "fix/Parser.h"
#include "../tests/fix_test_utils.h"

namespace {
    const std::string HEARTBEAT = fix_test::frame("35=0|49=SERVER|56=CLIENT|34=178|52=20240315-09:30:00.123|");

    const std::string ORDER = fix_test::frame(
        "35=D|49=CLIENT|56=BROKER|34=12|52=20240315-09:30:00.123|11=ORD-1|55=BTCUSDT|54=1|38=0.5|40=2|44=67123.45|59=0|"
        "60=20240315-09:30:00.123456|"
    );

    /// A market data snapshot with 20 repeating-group entries.
    std::string snapshot() {
        std::string body = "35=W|49=SERVER|56=CLIENT|34=99|52=20240315-09:30:00.123|55=BTCUSDT|268=20|";
        for (int i = 0; i < 20; ++i) {
            body += "269=" + std::to_string(i % 2) + "|270=6712" + std::to_string(i) + ".5|271=0." + std::to_string(i + 1) + "|";
        }
        return fix_test::frame(body);
    }

    const std::string SNAPSHOT = snapshot();

    void parse(benchmark::State& state, const std::string& input) {
        const scoof::fix::Parser parser;
        scoof::fix::MessageView<> message;
        if (!parser.parse(input, message).ok()) {
            state.SkipWithError("the input does not parse"); // would time the error path instead
            return;
        }
        for (auto _: state) {
            benchmark::DoNotOptimize(parser.parse(input, message));
            benchmark::DoNotOptimize(message);
        }
        state.SetBytesProcessed(state.iterations() * static_cast<std::int64_t>(input.size()));
        state.SetItemsProcessed(state.iterations());
    }
}

static void BM_ParseHeartbeat(benchmark::State& state) {
    parse(state, HEARTBEAT);
}
BENCHMARK(BM_ParseHeartbeat);

static void BM_ParseOrder(benchmark::State& state) {
    parse(state, ORDER);
}
BENCHMARK(BM_ParseOrder);

static void BM_ParseSnapshot(benchmark::State& state) {
    parse(state, SNAPSHOT);
}
BENCHMARK(BM_ParseSnapshot);
