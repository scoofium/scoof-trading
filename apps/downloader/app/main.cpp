// The bars downloader: a venue's bars of the past, fetched over its REST API and written to
// Parquet files, a file for each day of each instrument's bars. See downloader/DownloaderOptions.h
// for the options, and downloader/Download.h for what it does.
//
// It needs no API key: the data is public, and always mainnet's, as the recorder's is. What is
// fetched is kept as it comes, so that running it again goes on from where it stopped. Exits 0
// once every day asked for has its file, 1 if any has not, 2 for options it cannot take.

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
#include "adapter/okx/instrument/Symbology.h"
#include "connect/https/HttpsClient.h"
#include "downloader/Download.h"
#include "downloader/DownloadConfig.h"
#include "downloader/DownloaderOptions.h"
#include "downloader/DownloadLog.h"
#include "downloader/DownloadPlan.h"
#include "downloader/DownloadResult.h"
#include "downloader/PacedFetch.h"
#include "io/IOContext.h"
#include "model/domain/Currencies.h"
#include "model/domain/InstrumentId.h"
#include "model/instrument/Instruments.h"
#include "protocol/bybit/Endpoints.h"
#include "protocol/bybit/enums/Category.h"
#include "protocol/okx/Endpoints.h"

namespace {
    namespace downloader = scoof::downloader;

    // The venues this program fetches from, with the instrument each fetches unless told another.
    constexpr std::string_view BYBIT_DEFAULT = "BTCUSDT-LINEAR.BYBIT";
    constexpr std::string_view OKX_DEFAULT = "BTC-USDT-SWAP.OKX";

    // A line of the log, stamped with its UTC time to the second.
    void write_line(std::FILE* to, const std::string_view line) {
        const auto now = std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now());
        std::println(to, "{:%F %T} {}", now, line);
        std::fflush(to);
    }

    // The instruments the options ask for, by their ids.
    std::vector<std::string_view> instruments_of(const downloader::DownloaderOptions& options, const std::string_view default_instrument) {
        std::vector<std::string_view> ids(options.instruments.begin(), options.instruments.end());
        if (ids.empty()) {
            ids.push_back(default_instrument);
        }
        return ids;
    }

    // What the run comes to, as the program's exit code.
    int exit_code(const downloader::DownloadResult& result) {
        return result.complete() ? 0 : 1;
    }

    int download_bybit(const scoof::io::IOContext& context, const downloader::DownloaderOptions& options, const downloader::DownloadPlan& plan, const downloader::DownloadConfig& config,
                       const downloader::DownloadLog& log) {
        // The feed loads the lists of the categories asked for only: each is a request or more.
        std::set<scoof::bybit::Category> categories;
        for (const std::string_view id: instruments_of(options, BYBIT_DEFAULT)) {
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
        scoof::adapter::bybit::MarketFeed feed(context, downloader::paced_fetch(context, scoof::adapter::fetch_with(*http), options.pace), instruments, currencies,
                                               {.categories = std::vector(categories.begin(), categories.end())},
                                               downloader::download_callbacks<scoof::adapter::bybit::InstrumentLoadError>(log));
        return exit_code(downloader::run_download(context, feed, instruments, plan, config, log));
    }

    int download_okx(const scoof::io::IOContext& context, const downloader::DownloaderOptions& options, const downloader::DownloadPlan& plan, const downloader::DownloadConfig& config,
                     const downloader::DownloadLog& log) {
        for (const std::string_view id: instruments_of(options, OKX_DEFAULT)) {
            const auto instrument = scoof::InstrumentId::from(id);
            if (!instrument || !scoof::adapter::okx::inst_id(*instrument)) {
                std::println(stderr, "error: {} is no OKX instrument id, as {}", id, OKX_DEFAULT);
                return 2;
            }
        }
        auto http = scoof::https::HttpsClient::create(context, {.host = std::string(scoof::okx::REST_HOST)});
        if (!http) {
            std::println(stderr, "error: {}", http.error().message());
            return 1;
        }
        scoof::Instruments instruments;
        scoof::Currencies currencies;
        scoof::adapter::okx::ContractSizes sizes;
        scoof::adapter::okx::MarketFeed feed(context, downloader::paced_fetch(context, scoof::adapter::fetch_with(*http), options.pace), instruments, currencies, sizes, {},
                                             downloader::download_callbacks<scoof::adapter::okx::InstrumentLoadError>(log));
        return exit_code(downloader::run_download(context, feed, instruments, plan, config, log));
    }
}

int main(const int argc, char** argv) {
    const auto usage = [] {
        return std::format("usage: scoof_downloader\n{}\n  venues: bybit, okx, each with an instrument of its own fetched by default,\n"
                           "          {} and {}",
                           downloader::DOWNLOADER_USAGE, BYBIT_DEFAULT, OKX_DEFAULT);
    };
    const std::vector<std::string_view> args(argv + 1, argv + argc);
    const auto options = downloader::parse_downloader_options(args);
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

    const auto today = std::chrono::floor<std::chrono::days>(std::chrono::system_clock::now());
    const auto plan = downloader::plan_download(*options, bybit ? BYBIT_DEFAULT : OKX_DEFAULT, today);
    if (!plan) {
        std::println(stderr, "error: {}\n{}", plan.error().detail, usage());
        return 2;
    }
    const downloader::DownloadLog log{
        .info = [](const std::string_view line) { write_line(stdout, line); },
        .error = [](const std::string_view line) { write_line(stderr, line); },
    };
    const downloader::DownloadConfig config{.retries = options->retries};

    // The loop first, so that it outlives the feed, whose requests run on it.
    const scoof::io::IOContext context;
    return bybit ? download_bybit(context, *options, *plan, config, log) : download_okx(context, *options, *plan, config, log);
}
