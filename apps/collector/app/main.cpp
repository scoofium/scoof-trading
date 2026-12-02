// The market data collector: a venue's public market data, live, written to Parquet files that
// libstore's readers, and so backtests, read back: trades, quotes, order books, perpetuals'
// funding rates and contracts' liquidations, of the instruments asked for, a file each period
// of each. See
// collector/CollectorOptions.h for the options, and collector/Recording.h for what it does.
//
// It needs no API key: the data is public, and always mainnet's, which demo trading trades on
// too. Stops on Ctrl+C or SIGTERM, or after --seconds, with every file complete.
//
// The password of the Redis server --redis names, if it asks for one, comes from the
// environment, never the command line: SCOOF_REDIS_PASSWORD, and SCOOF_REDIS_USER for a user
// other than "default"; so do the credentials of the database --tsdb names, as scoof_robot
// takes them: SCOOF_TSDB_TOKEN, or SCOOF_TSDB_USER and SCOOF_TSDB_PASSWORD.

#include <chrono>
#include <cstdio>
#include <expected>
#include <filesystem>
#include <format>
#include <memory>
#include <optional>
#include <print>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "adapter/binance/feed/MarketFeed.h"
#include "adapter/binance/instrument/InstrumentLoadError.h"
#include "adapter/binance/protocol/Endpoints.h"
#include "adapter/bybit/feed/MarketFeed.h"
#include "adapter/bybit/instrument/InstrumentLoadError.h"
#include "adapter/bybit/instrument/Symbology.h"
#include "adapter/bybit/protocol/Endpoints.h"
#include "adapter/bybit/protocol/enums/Category.h"
#include "adapter/common/feed/FeedData.h"
#include "adapter/common/rest/RestFetch.h"
#include "adapter/okx/feed/MarketFeed.h"
#include "adapter/okx/instrument/InstrumentLoadError.h"
#include "adapter/okx/protocol/Endpoints.h"
#include "cli/Environment.h"
#include "cli/Venue.h"
#include "collector/CollectorErrc.h"
#include "collector/CollectorError.h"
#include "collector/CollectorOptions.h"
#include "collector/InstrumentPages.h"
#include "collector/MarketCollector.h"
#include "collector/MarketTap.h"
#include "collector/Recording.h"
#include "collector/redis/CollectorPublisher.h"
#include "collector/redis/CollectorPublisherConfig.h"
#include "collector/tsdb/TsdbTap.h"
#include "connect/https/HttpsClient.h"
#include "connect/ilp/IlpOptions.h"
#include "connect/io/IOContext.h"
#include "connect/redis/RedisClient.h"
#include "connect/redis/RedisOptions.h"
#include "model/domain/Currencies.h"
#include "model/domain/InstrumentId.h"
#include "model/instrument/Instruments.h"
#include "output/report/ConsoleReporter.h"
#include "output/report/ReportLevel.h"
#include "output/report/Reporter.h"
#include "store/recording/RecordingLayout.h"
#include "tsdb/questdb/QuestDb.h"
#include "tsdb/sink/TsdbSink.h"

namespace {
    namespace cli = scoof::cli;
    namespace collector = scoof::collector;

    // The Redis server --redis names, if it names one, and what is written to it.
    struct Monitoring final {
        std::optional<scoof::redis::RedisClient> client;
        collector::CollectorPublisherConfig config;
    };

    // What writes how the recording of `market` goes to Redis, started, with the feed's counters
    // as `feed` reads them; none without --redis.
    std::unique_ptr<collector::CollectorPublisher> publishing(const Monitoring& monitoring, const scoof::io::IOContext& context, const collector::MarketCollector& market,
                                                            collector::CollectorPublisher::FeedStats feed, scoof::output::Reporter& reporter) {
        if (!monitoring.client) {
            return nullptr;
        }
        auto publisher = std::make_unique<collector::CollectorPublisher>(context, *monitoring.client, market, std::move(feed), reporter, monitoring.config);
        publisher->start();
        return publisher;
    }

    // The minute a list of instruments is saved at, UTC: now.
    scoof::store::SavedAt saved_now() {
        return std::chrono::floor<std::chrono::minutes>(std::chrono::system_clock::now());
    }

    // Bybit's instruments request, whose responses are saved with the recording.
    constexpr std::string_view BYBIT_INSTRUMENTS_PATH = "/v5/market/instruments-info";
    // OKX's.
    constexpr std::string_view OKX_INSTRUMENTS_PATH = "/api/v5/public/instruments";

    int record_bybit(const scoof::io::IOContext& context, collector::MarketCollector& market, const collector::RecordingPlan& plan, scoof::output::Reporter& reporter,
                     const Monitoring& monitoring, collector::MarketTap* tap) {
        // The feed loads the lists of the categories recorded only: each is a request or more.
        std::set<scoof::bybit::Category> categories;
        for (const std::string& id: plan.instruments) {
            const auto instrument = scoof::InstrumentId::from(id);
            const auto symbol = instrument ? scoof::adapter::bybit::bybit_symbol(*instrument) : std::nullopt;
            if (!symbol) {
                std::println(stderr, "error: {} is no Bybit instrument id, as {}", id, cli::default_instrument(cli::Venue::bybit));
                return 2;
            }
            categories.insert(symbol->category);
        }
        auto http = scoof::https::HttpsClient::create(context, {.host = std::string(scoof::bybit::MAINNET_REST_HOST)});
        if (!http) {
            std::println(stderr, "error: {}", http.error().message());
            return 1;
        }
        // The pages of an instrument's category are those of its target's, the cursor's after.
        collector::InstrumentPages pages;
        const auto save = [&pages](const scoof::InstrumentId& instrument, const std::filesystem::path& directory) -> std::expected<void, collector::CollectorError> {
            const auto symbol = scoof::adapter::bybit::bybit_symbol(instrument);
            if (!symbol) { // its id was read as Bybit's already: not to be
                return std::unexpected(collector::CollectorError{collector::CollectorErrc::unknown_instrument, std::format("{} is no Bybit instrument id", instrument.value())});
            }
            return collector::save_instruments(directory, pages.of(scoof::bybit::instruments_info_target(symbol->category)), saved_now());
        };
        scoof::Instruments instruments;
        scoof::Currencies currencies;
        scoof::adapter::bybit::MarketFeed feed(context, pages.keeping(scoof::adapter::fetch_with(*http), std::string(BYBIT_INSTRUMENTS_PATH)), instruments, currencies,
                                               {.categories = std::vector(categories.begin(), categories.end())},
                                               collector::recording_callbacks<scoof::adapter::bybit::InstrumentLoadError>(market, reporter, tap));
        const auto publisher = publishing(monitoring, context, market, [&feed] { return feed.stats(); }, reporter);
        return collector::run_recording(context, feed, instruments, market, plan, reporter, save);
    }

    int record_binance(const scoof::io::IOContext& context, collector::MarketCollector& market, const collector::RecordingPlan& plan, scoof::output::Reporter& reporter,
                       const Monitoring& monitoring, collector::MarketTap* tap) {
        auto http = scoof::https::HttpsClient::create(context, {.host = std::string(scoof::binance::MAINNET_REST_HOST)});
        if (!http) {
            std::println(stderr, "error: {}", http.error().message());
            return 1;
        }
        // Binance lists every contract in one answer, which is saved whole.
        collector::InstrumentPages pages;
        const auto save = [&pages](const scoof::InstrumentId&, const std::filesystem::path& directory) {
            return collector::save_instruments(directory, pages.of(scoof::binance::EXCHANGE_INFO_TARGET), saved_now());
        };
        scoof::Instruments instruments;
        scoof::Currencies currencies;
        scoof::adapter::binance::MarketFeed feed(context, pages.keeping(scoof::adapter::fetch_with(*http), std::string(scoof::binance::EXCHANGE_INFO_TARGET)), instruments,
                                                 currencies, {}, collector::recording_callbacks<scoof::adapter::binance::InstrumentLoadError>(market, reporter, tap));
        const auto publisher = publishing(monitoring, context, market, [&feed] { return feed.stats(); }, reporter);
        return collector::run_recording(context, feed, instruments, market, plan, reporter, save);
    }

    int record_okx(const scoof::io::IOContext& context, collector::MarketCollector& market, const collector::RecordingPlan& plan, scoof::output::Reporter& reporter,
                   const Monitoring& monitoring, collector::MarketTap* tap) {
        auto http = scoof::https::HttpsClient::create(context, {.host = std::string(scoof::okx::REST_HOST)});
        if (!http) {
            std::println(stderr, "error: {}", http.error().message());
            return 1;
        }
        // OKX's saved lists are read whatever their types, so all of them are saved.
        collector::InstrumentPages pages;
        const auto save = [&pages](const scoof::InstrumentId&, const std::filesystem::path& directory) {
            return collector::save_instruments(directory, pages.of(OKX_INSTRUMENTS_PATH), saved_now());
        };
        scoof::Instruments instruments;
        scoof::Currencies currencies;
        scoof::adapter::okx::MarketFeed feed(context, pages.keeping(scoof::adapter::fetch_with(*http), std::string(OKX_INSTRUMENTS_PATH)), instruments, currencies, {},
                                             collector::recording_callbacks<scoof::adapter::okx::InstrumentLoadError>(market, reporter, tap));
        const auto publisher = publishing(monitoring, context, market, [&feed] { return feed.stats(); }, reporter);
        return collector::run_recording(context, feed, instruments, market, plan, reporter, save);
    }
}

int main(const int argc, char** argv) {
    const auto usage = [] { return std::format("usage: scoof_collector [options]\n{}\n{}", collector::COLLECTOR_USAGE, cli::VENUES_USAGE); };
    const std::vector<std::string_view> args(argv + 1, argv + argc);
    const auto options = collector::parse_collector_options(args);
    if (!options) {
        std::println(stderr, "error: {}\n{}", options.error().detail, usage());
        return 2;
    }
    if (options->help) {
        std::println("{}", usage());
        return 0;
    }
    collector::RecordingPlan plan{
        .instruments = options->instruments,
        .data = options->data,
        .stats_every = options->stats_every,
        .duration = options->duration,
    };
    if (plan.instruments.empty()) {
        plan.instruments.emplace_back(cli::default_instrument(options->venue));
    }
    // Each line stamped, as the log of a recording is read once it is over.
    scoof::output::ConsoleReporter reporter(scoof::output::ReportLevel::info, scoof::output::ConsoleReporter::Stamps::stamped);

    // The loop first, so that it outlives the feed, whose streams run on it; the collector
    // before the feed too, as the feed's callbacks record to it; the Redis client before
    // both, as the publisher, which goes with the feed, sends through it.
    const scoof::io::IOContext context;
    Monitoring monitoring;
    if (!options->redis_host.empty()) {
        scoof::redis::RedisOptions redis;
        redis.client_name = "scoof_collector";
        const cli::EnvLookup env = cli::process_environment();
        redis.username = cli::environment_value(env, "SCOOF_REDIS_USER").value_or(redis.username);
        redis.password = cli::environment_value(env, "SCOOF_REDIS_PASSWORD").value_or("");
        // The client's own lines are not logged: it tries to connect again every second, which
        // would fill the log while Redis is down. The publisher says once that it fails.
        auto client = scoof::redis::RedisClient::create(context, {.host = options->redis_host, .port = options->redis_port}, std::move(redis));
        if (!client) {
            std::println(stderr, "error: no Redis client of {}:{}: {}", options->redis_host, options->redis_port, client.error().message());
            return 1;
        }
        monitoring.client.emplace(std::move(*client));
        std::string instruments;
        for (const std::string& id: plan.instruments) {
            instruments += instruments.empty() ? id : "," + id;
        }
        std::string data;
        for (const scoof::adapter::FeedData kind: plan.data) {
            data += std::format("{}{}", data.empty() ? "" : ",", kind);
        }
        monitoring.config.prefix = options->redis_prefix;
        monitoring.config.meta = {
            {"venue", std::string(cli::to_string(options->venue))},
            {"instruments", std::move(instruments)},
            {"data", std::move(data)},
            {"out", options->out.string()},
            {"period_minutes", std::to_string(options->period.count())},
        };
        reporter.info("writing how the recording goes to Redis at {}:{}, under {}:", options->redis_host, options->redis_port, options->redis_prefix);
    }
    collector::MarketCollector market({.directory = options->out, .period = options->period});
    // The database --tsdb names, if it names one, a QuestDB, the one database the program knows:
    // before the feed, whose callbacks write to it, and closed, what is left sent, once the
    // recording is over.
    std::unique_ptr<scoof::tsdb::TsdbSink> sink;
    std::unique_ptr<collector::TsdbTap> tap;
    if (!options->tsdb_host.empty()) {
        const cli::EnvLookup env = cli::process_environment();
        scoof::ilp::IlpOptions tsdb;
        tsdb.username = cli::environment_value(env, "SCOOF_TSDB_USER").value_or("");
        tsdb.password = cli::environment_value(env, "SCOOF_TSDB_PASSWORD").value_or("");
        tsdb.token = cli::environment_value(env, "SCOOF_TSDB_TOKEN").value_or("");
        auto made = scoof::tsdb::TsdbSink::create(context, scoof::tsdb::questdb::QuestDb(), {.host = options->tsdb_host, .port = options->tsdb_port}, tsdb,
                                                  reporter, {.table_prefix = options->tsdb_prefix});
        if (!made) {
            std::println(stderr, "error: no tsdb client of {}:{}: {}", options->tsdb_host, options->tsdb_port, made.error().message());
            return 1;
        }
        sink = std::move(*made);
        tap = std::make_unique<collector::TsdbTap>(*sink, plan.data);
        reporter.info("writing the recording to the tsdb at {}:{} too{}", options->tsdb_host, options->tsdb_port,
                      options->tsdb_prefix.empty() ? std::string() : ", tables named " + options->tsdb_prefix + "...");
    }
    int code = 2;
    switch (options->venue) {
        case cli::Venue::binance: code = record_binance(context, market, plan, reporter, monitoring, tap.get()); break;
        case cli::Venue::bybit:   code = record_bybit(context, market, plan, reporter, monitoring, tap.get()); break;
        case cli::Venue::okx:     code = record_okx(context, market, plan, reporter, monitoring, tap.get()); break;
    }
    if (sink) {
        sink->close();
    }
    return code;
}
