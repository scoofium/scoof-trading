// The bars downloader: a venue's bars of the past, fetched over its REST API and written to
// Parquet files, a file for each day of each instrument's bars. See downloader/DownloaderOptions.h
// for the options, and downloader/Download.h for what it does.
//
// It needs no API key: the data is public, and always mainnet's, as the collector's is. What is
// fetched is kept as it comes, so that running it again goes on from where it stopped. Exits 0
// once every day asked for has its file, 1 if any has not, 2 for options it cannot take.

#include <chrono>
#include <cstdio>
#include <format>
#include <optional>
#include <print>
#include <set>
#include <string_view>
#include <vector>

#include "adapter/binance/feed/MarketFeed.h"
#include "adapter/binance/instrument/InstrumentLoadError.h"
#include "adapter/binance/instrument/Symbology.h"
#include "adapter/binance/protocol/Endpoints.h"
#include "adapter/bybit/feed/MarketFeed.h"
#include "adapter/bybit/instrument/InstrumentLoadError.h"
#include "adapter/bybit/instrument/Symbology.h"
#include "adapter/bybit/protocol/Endpoints.h"
#include "adapter/bybit/protocol/enums/Category.h"
#include "adapter/common/rest/RestFetch.h"
#include "adapter/okx/feed/MarketFeed.h"
#include "adapter/okx/instrument/InstrumentLoadError.h"
#include "adapter/okx/instrument/Symbology.h"
#include "adapter/okx/protocol/Endpoints.h"
#include "cli/Venue.h"
#include "connect/https/HttpsClient.h"
#include "connect/io/IOContext.h"
#include "downloader/Download.h"
#include "downloader/DownloadConfig.h"
#include "downloader/DownloadPlan.h"
#include "downloader/DownloadResult.h"
#include "downloader/DownloaderOptions.h"
#include "downloader/PacedFetch.h"
#include "model/domain/Currencies.h"
#include "model/domain/InstrumentId.h"
#include "model/instrument/Instruments.h"
#include "output/report/ConsoleReporter.h"
#include "output/report/ReportLevel.h"
#include "output/report/Reporter.h"

namespace {
    namespace cli = scoof::cli;
    namespace downloader = scoof::downloader;

    // What the run comes to, as the program's exit code.
    int exit_code(const downloader::DownloadResult& result) {
        return result.complete() ? 0 : 1;
    }

    int download_bybit(const scoof::io::IOContext& context, const downloader::DownloaderOptions& options, const downloader::DownloadPlan& plan, const downloader::DownloadConfig& config,
                       scoof::output::Reporter& reporter) {
        // The feed loads the lists of the categories asked for only: each is a request or more.
        std::set<scoof::bybit::Category> categories;
        for (const scoof::InstrumentId& instrument: plan.instruments) {
            const auto symbol = scoof::adapter::bybit::bybit_symbol(instrument);
            if (!symbol) {
                std::println(stderr, "error: {} is no Bybit instrument id, as {}", instrument.value(), cli::default_instrument(cli::Venue::bybit));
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
                                               downloader::download_callbacks<scoof::adapter::bybit::InstrumentLoadError>(reporter));
        return exit_code(downloader::run_download(context, feed, instruments, plan, config, reporter));
    }

    int download_binance(const scoof::io::IOContext& context, const downloader::DownloaderOptions& options, const downloader::DownloadPlan& plan,
                         const downloader::DownloadConfig& config, scoof::output::Reporter& reporter) {
        for (const scoof::InstrumentId& instrument: plan.instruments) {
            if (!scoof::adapter::binance::binance_symbol(instrument)) {
                std::println(stderr, "error: {} is no Binance instrument id, as {}", instrument.value(), cli::default_instrument(cli::Venue::binance));
                return 2;
            }
        }
        auto http = scoof::https::HttpsClient::create(context, {.host = std::string(scoof::binance::MAINNET_REST_HOST)});
        if (!http) {
            std::println(stderr, "error: {}", http.error().message());
            return 1;
        }
        scoof::Instruments instruments;
        scoof::Currencies currencies;
        scoof::adapter::binance::MarketFeed feed(context, downloader::paced_fetch(context, scoof::adapter::fetch_with(*http), options.pace), instruments, currencies, {},
                                                 downloader::download_callbacks<scoof::adapter::binance::InstrumentLoadError>(reporter));
        return exit_code(downloader::run_download(context, feed, instruments, plan, config, reporter));
    }

    int download_okx(const scoof::io::IOContext& context, const downloader::DownloaderOptions& options, const downloader::DownloadPlan& plan, const downloader::DownloadConfig& config,
                     scoof::output::Reporter& reporter) {
        for (const scoof::InstrumentId& instrument: plan.instruments) {
            if (!scoof::adapter::okx::inst_id(instrument)) {
                std::println(stderr, "error: {} is no OKX instrument id, as {}", instrument.value(), cli::default_instrument(cli::Venue::okx));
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
        scoof::adapter::okx::MarketFeed feed(context, downloader::paced_fetch(context, scoof::adapter::fetch_with(*http), options.pace), instruments, currencies, {},
                                             downloader::download_callbacks<scoof::adapter::okx::InstrumentLoadError>(reporter));
        return exit_code(downloader::run_download(context, feed, instruments, plan, config, reporter));
    }
}

int main(const int argc, char** argv) {
    const auto usage = [] { return std::format("usage: scoof_downloader\n{}\n{}", downloader::DOWNLOADER_USAGE, cli::VENUES_USAGE); };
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

    const auto today = std::chrono::floor<std::chrono::days>(std::chrono::system_clock::now());
    const auto plan = downloader::plan_download(*options, cli::default_instrument(options->venue), today);
    if (!plan) {
        std::println(stderr, "error: {}\n{}", plan.error().detail, usage());
        return 2;
    }
    // Each line stamped, as the log of a download is read once it is over.
    scoof::output::ConsoleReporter reporter(scoof::output::ReportLevel::info, scoof::output::ConsoleReporter::Stamps::stamped);
    const downloader::DownloadConfig config{.retries = options->retries};

    // The loop first, so that it outlives the feed, whose requests run on it.
    const scoof::io::IOContext context;
    switch (options->venue) {
        case cli::Venue::binance: return download_binance(context, *options, *plan, config, reporter);
        case cli::Venue::bybit:   return download_bybit(context, *options, *plan, config, reporter);
        case cli::Venue::okx:     return download_okx(context, *options, *plan, config, reporter);
    }
    return 2;
}
