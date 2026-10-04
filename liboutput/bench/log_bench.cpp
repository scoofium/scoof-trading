// The cost a thread pays to log, which is what liblog exists to keep low and steady: per call,
// at percentiles, whatever the sink does. Prints one line per case; has its own main().
//
// Usage: log_bench [name-substring]

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <print>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "output/AsyncWriter.h"
#include "output/FileSink.h"
#include "output/Logger.h"

namespace {
    using Clock = std::chrono::steady_clock;
    using namespace std::chrono_literals;
    using scoof::output::AsyncWriter;
    using scoof::output::Logger;

    class NullSink final: public scoof::output::Sink {
    public:
        void write(std::string_view) override {}
    };

    // A disk that stalls: every batch takes 20 ms.
    class SlowSink final: public scoof::output::Sink {
    public:
        void write(std::string_view) override {
            std::this_thread::sleep_for(20ms);
        }
    };

    void report(const std::string_view name, std::vector<Clock::duration>& samples, const std::uint64_t dropped) {
        std::ranges::sort(samples);
        const auto ns = [&](const double q) {
            const auto index = static_cast<std::size_t>(q * static_cast<double>(samples.size() - 1));
            return std::chrono::duration<double, std::nano>(samples[index]).count();
        };
        std::println("{:<34} p50 {:6.0f} ns  p99 {:6.0f}  p99.9 {:6.0f}  p99.99 {:7.0f}  max {:8.0f}  dropped {}", name, ns(0.5), ns(0.99),
                     ns(0.999), ns(0.9999), ns(1.0), dropped);
        std::fflush(stdout);
    }

    // `calls` timed calls of `call`, a microsecond apart: a busy, not saturated, producer.
    template<typename Call>
    std::vector<Clock::duration> time_calls(const int calls, Call&& call) {
        std::vector<Clock::duration> samples;
        samples.reserve(static_cast<std::size_t>(calls));
        for (int i = 0; i < calls; ++i) {
            const auto start = Clock::now();
            call(i);
            samples.push_back(Clock::now() - start);
            const auto until = start + 1us;
            while (Clock::now() < until) {}
        }
        return samples;
    }

    void bench_write(const std::string_view name, std::unique_ptr<scoof::output::Sink> sink) {
        AsyncWriter writer(std::move(sink));
        writer.prepare();
        const std::string record(64, 'x');
        auto samples = time_calls(500'000, [&](int) { static_cast<void>(writer.write(record)); });
        report(name, samples, writer.dropped());
    }

    void bench_logger(const std::string_view name, std::unique_ptr<scoof::output::Sink> sink) {
        AsyncWriter writer(std::move(sink));
        writer.prepare();
        Logger logger(writer);
        auto samples = time_calls(500'000, [&](const int i) { static_cast<void>(logger.info("quote {} bid {} ask {} size {}", "BTCUSDT-LINEAR.BYBIT", 65000.5 + i, 65001.0 + i, 0.125)); });
        report(name, samples, writer.dropped());
    }

    void bench_clock() {
        auto samples = time_calls(500'000, [](int) {});
        report("(timing overhead, empty call)", samples, 0);
    }
}

int main(const int argc, char** argv) {
    const std::string_view filter = argc > 1 ? argv[1] : "";
    const auto selected = [filter](const std::string_view name) { return name.contains(filter); };
    const auto path = std::filesystem::temp_directory_path() / "log_bench.log";

    if (selected("clock")) {
        bench_clock();
    }
    if (selected("write null")) {
        bench_write("write 64B, null sink", std::make_unique<NullSink>());
    }
    if (selected("write file")) {
        std::filesystem::remove(path);
        bench_write("write 64B, file sink", std::move(*scoof::output::FileSink::open(path)));
    }
    if (selected("write slow")) {
        bench_write("write 64B, sink stalling 20ms", std::make_unique<SlowSink>());
    }
    if (selected("logger null")) {
        bench_logger("logger 4 args, null sink", std::make_unique<NullSink>());
    }
    if (selected("logger file")) {
        std::filesystem::remove(path);
        bench_logger("logger 4 args, file sink", std::move(*scoof::output::FileSink::open(path)));
    }
    if (selected("logger slow")) {
        bench_logger("logger 4 args, sink stalling 20ms", std::make_unique<SlowSink>());
    }
    std::filesystem::remove(path);
}
