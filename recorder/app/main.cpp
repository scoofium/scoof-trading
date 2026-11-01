// The market data recorder: a venue's public market data, live, written to Parquet files that
// libstore's readers, and so backtests, read back: trades, quotes, order books and perpetuals'
// funding rates, of the instruments asked for, a file each period of each. See
// recorder/RecorderOptions.h for the options, and recorder/Recording.h for what it does.
//
// It needs no API key: the data is public, and always mainnet's, which demo trading trades on
// too. Stops on Ctrl+C or SIGTERM, or after --seconds, with every file complete.

#include <chrono>
#include <cstdio>
#include <format>
#include <optional>
#include <print>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "adapter/bybit/feed/MarketFeed.h"
#include "adapter/bybit/instrument/InstrumentLoadError.h"
#include "adapter/bybit/instrument/Symbology.h"
#include "adapter/common/rest/RestFetch.h"
#include "adapter/okx/feed/MarketFeed.h"
#include "adapter/okx/instrument/ContractSizes.h"
#include "adapter/okx/instrument/InstrumentLoadError.h"
#include "connect/https/HttpsClient.h"
#include "io/IOContext.h"
#include "model/domain/Currencies.h"
#include "model/domain/InstrumentId.h"
#include "model/instrument/Instruments.h"
#include "protocol/bybit/Endpoints.h"
#include "protocol/bybit/enums/Category.h"
#include "protocol/okx/Endpoints.h"
#include "recorder/MarketRecorder.h"
#include "recorder/RecorderLog.h"
#include "recorder/RecorderOptions.h"
#include "recorder/Recording.h"

namespace {
    namespace recorder = scoof::recorder;

    // The venues this program records, with the instrument each records unless told another.
    constexpr std::string_view BYBIT_DEFAULT = "BTCUSDT-LINEAR.BYBIT";
    constexpr std::string_view OKX_DEFAULT = "BTC-USDT-SWAP.OKX";

    // A line of the log, stamped with its UTC time to the second.
    void write_line(std::FILE* to, const std::string_view line) {
        const auto now = std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now());
        std::println(to, "{:%F %T} {}", now, line);
        std::fflush(to);
    }

    // Bybit's feed loads the lists of the categories recorded only: each is a request or more.
    int record_bybit(const scoof::io::IOContext& context, recorder::MarketRecorder& market, const recorder::RecordingPlan& plan, const recorder::RecorderLog& log) {
        std::set<scoof::bybit::Category> categories;
        for (const std::string& id: plan.instruments) {
            const auto instrument = scoof::InstrumentId::from(id);
            const auto symbol = instrument ? scoof::adapter::bybit::bybit_symbol(*instrument) : std::nullopt;
            if (!symbol) {
                std::println(stderr, "error: {} is no Bybit instrument id, as {}", id, BYBIT_DEFAULT);
                return 2;
            }
            categories.insert(symbol->category);
        }
        auto http = scoof::https::HttpsClient::create(context, {.host = std::string(scoof::bybit::MAINNET_REST_HOST)});
        if (!http) {
            std::println(stderr, "error: {}", http.error().message());
            return 1;
        }
        scoof::Instruments instruments;
        scoof::Currencies currencies;
        scoof::adapter::bybit::MarketFeed feed(context, scoof::adapter::fetch_with(*http), instruments, currencies,
                                               {.categories = std::vector(categories.begin(), categories.end())},
                                               recorder::recording_callbacks<scoof::adapter::bybit::InstrumentLoadError>(market, log));
        return recorder::run_recording(context, feed, instruments, market, plan, log);
    }

    int record_okx(const scoof::io::IOContext& context, recorder::MarketRecorder& market, const recorder::RecordingPlan& plan, const recorder::RecorderLog& log) {
        auto http = scoof::https::HttpsClient::create(context, {.host = std::string(scoof::okx::REST_HOST)});
        if (!http) {
            std::println(stderr, "error: {}", http.error().message());
            return 1;
        }
        scoof::Instruments instruments;
        scoof::Currencies currencies;
        scoof::adapter::okx::ContractSizes sizes;
        scoof::adapter::okx::MarketFeed feed(context, scoof::adapter::fetch_with(*http), instruments, currencies, sizes, {},
                                             recorder::recording_callbacks<scoof::adapter::okx::InstrumentLoadError>(market, log));
        return recorder::run_recording(context, feed, instruments, market, plan, log);
    }
}

int main(const int argc, char** argv) {
    const auto usage = [] {
        return std::format("usage: scoof_recorder [options]\n{}\n  venues: bybit, okx, each with an instrument of its own recorded by default,\n"
                           "          {} and {}",
                           recorder::RECORDER_USAGE, BYBIT_DEFAULT, OKX_DEFAULT);
    };
    const std::vector<std::string_view> args(argv + 1, argv + argc);
    const auto options = recorder::parse_recorder_options(args);
    if (!options) {
        std::println(stderr, "error: {}\n{}", options.error().detail, usage());
        return 2;
    }
    if (options->help) {
        std::println("{}", usage());
        return 0;
    }
    const bool bybit = options->venue == "bybit";
    if (!bybit && options->venue != "okx") {
        std::println(stderr, "error: no venue {}: bybit or okx\n{}", options->venue, usage());
        return 2;
    }

    recorder::RecordingPlan plan{
        .instruments = options->instruments,
        .data = options->data,
        .stats_every = options->stats_every,
        .duration = options->duration,
    };
    if (plan.instruments.empty()) {
        plan.instruments.emplace_back(bybit ? BYBIT_DEFAULT : OKX_DEFAULT);
    }
    const recorder::RecorderLog log{
        .info = [](const std::string_view line) { write_line(stdout, line); },
        .error = [](const std::string_view line) { write_line(stderr, line); },
    };

    // The loop first, so that it outlives the feed, whose streams run on it; the recorder
    // before the feed too, as the feed's callbacks record to it.
    const scoof::io::IOContext context;
    recorder::MarketRecorder market({.directory = options->out, .period = options->period});
    return bybit ? record_bybit(context, market, plan, log) : record_okx(context, market, plan, log);
}
