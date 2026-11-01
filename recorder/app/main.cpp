// The market data recorder: a venue's public market data, live, written to Parquet files that
// libstore's readers, and so backtests, read back: trades, quotes, order books and perpetuals'
// funding rates, of the instruments asked for, a file each period of each. See
// recorder/RecorderOptions.h for the options, and recorder/Recording.h for what it does.
//
// It needs no API key: the data is public, and always mainnet's, which demo trading trades on
// too. Stops on Ctrl+C or SIGTERM, or after --seconds, with every file complete.
//
// The password of the Redis server --redis names, if it asks for one, comes from the
// environment, never the command line: SCOOF_REDIS_PASSWORD, and SCOOF_REDIS_USER for a user
// other than "default", as scoof_robot takes them.

#include <chrono>
#include <cstdio>
#include <cstdlib>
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

#include "adapter/bybit/feed/MarketFeed.h"
#include "adapter/bybit/instrument/InstrumentLoadError.h"
#include "adapter/bybit/instrument/Symbology.h"
#include "adapter/common/rest/RestFetch.h"
#include "adapter/okx/feed/MarketFeed.h"
#include "adapter/okx/instrument/ContractSizes.h"
#include "adapter/okx/instrument/InstrumentLoadError.h"
#include "adapter/common/feed/FeedData.h"
#include "connect/https/HttpsClient.h"
#include "connect/redis/RedisClient.h"
#include "connect/redis/RedisOptions.h"
#include "io/IOContext.h"
#include "model/domain/Currencies.h"
#include "model/domain/InstrumentId.h"
#include "model/instrument/Instruments.h"
#include "protocol/bybit/Endpoints.h"
#include "protocol/bybit/enums/Category.h"
#include "protocol/okx/Endpoints.h"
#include "recorder/InstrumentPages.h"
#include "recorder/MarketRecorder.h"
#include "recorder/RecorderErrc.h"
#include "recorder/RecorderError.h"
#include "recorder/RecorderLog.h"
#include "recorder/RecorderOptions.h"
#include "recorder/Recording.h"
#include "recorder/redis/RecorderPublisher.h"
#include "recorder/redis/RecorderPublisherConfig.h"
#include "store/recording/RecordingLayout.h"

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
    // The value of the environment variable `name`, or `fallback` when it is not set.
    std::string from_environment(const char* name, std::string fallback) {
        const char* value = std::getenv(name);
        return value != nullptr && *value != '\0' ? std::string(value) : std::move(fallback);
    }

    // The Redis server --redis names, if it names one, and what is written to it.
    struct Monitoring final {
        std::optional<scoof::redis::RedisClient> client;
        recorder::RecorderPublisherConfig config;
    };

    // What writes how the recording of `market` goes to Redis, started, `feed` reading the
    // feed's counters; none without --redis.
    std::unique_ptr<recorder::RecorderPublisher> publishing(const Monitoring& monitoring, const scoof::io::IOContext& context, const recorder::MarketRecorder& market,
                                                            recorder::RecorderPublisher::FeedStats feed, const recorder::RecorderLog& log) {
        if (!monitoring.client) {
            return nullptr;
        }
        auto publisher = std::make_unique<recorder::RecorderPublisher>(context, *monitoring.client, market, std::move(feed), log, monitoring.config);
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

    int record_bybit(const scoof::io::IOContext& context, recorder::MarketRecorder& market, const recorder::RecordingPlan& plan, const recorder::RecorderLog& log,
                     const Monitoring& monitoring) {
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
        // The pages of an instrument's category are those of its target's, the cursor's after.
        recorder::InstrumentPages pages;
        const auto save = [&pages](const scoof::InstrumentId& instrument, const std::filesystem::path& directory) -> std::expected<void, recorder::RecorderError> {
            const auto symbol = scoof::adapter::bybit::bybit_symbol(instrument);
            if (!symbol) { // its id was read as Bybit's already: not to be
                return std::unexpected(recorder::RecorderError{recorder::RecorderErrc::unknown_instrument, std::format("{} is no Bybit instrument id", instrument.value())});
            }
            return recorder::save_instruments(directory, pages.of(scoof::bybit::instruments_info_target(symbol->category)), saved_now());
        };
        scoof::Instruments instruments;
        scoof::Currencies currencies;
        scoof::adapter::bybit::MarketFeed feed(context, pages.keeping(scoof::adapter::fetch_with(*http), std::string(BYBIT_INSTRUMENTS_PATH)), instruments, currencies,
                                               {.categories = std::vector(categories.begin(), categories.end())},
                                               recorder::recording_callbacks<scoof::adapter::bybit::InstrumentLoadError>(market, log));
        const auto publisher = publishing(monitoring, context, market, [&feed] { return feed.stats(); }, log);
        return recorder::run_recording(context, feed, instruments, market, plan, log, save);
    }

    int record_okx(const scoof::io::IOContext& context, recorder::MarketRecorder& market, const recorder::RecordingPlan& plan, const recorder::RecorderLog& log,
                   const Monitoring& monitoring) {
        auto http = scoof::https::HttpsClient::create(context, {.host = std::string(scoof::okx::REST_HOST)});
        if (!http) {
            std::println(stderr, "error: {}", http.error().message());
            return 1;
        }
        // OKX's saved lists are read whatever their types, so all of them are saved.
        recorder::InstrumentPages pages;
        const auto save = [&pages](const scoof::InstrumentId&, const std::filesystem::path& directory) {
            return recorder::save_instruments(directory, pages.of(OKX_INSTRUMENTS_PATH), saved_now());
        };
        scoof::Instruments instruments;
        scoof::Currencies currencies;
        scoof::adapter::okx::ContractSizes sizes;
        scoof::adapter::okx::MarketFeed feed(context, pages.keeping(scoof::adapter::fetch_with(*http), std::string(OKX_INSTRUMENTS_PATH)), instruments, currencies, sizes, {},
                                             recorder::recording_callbacks<scoof::adapter::okx::InstrumentLoadError>(market, log));
        const auto publisher = publishing(monitoring, context, market, [&feed] { return feed.stats(); }, log);
        return recorder::run_recording(context, feed, instruments, market, plan, log, save);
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
    // before the feed too, as the feed's callbacks record to it; the Redis client before
    // both, as the publisher, which goes with the feed, sends through it.
    const scoof::io::IOContext context;
    Monitoring monitoring;
    if (!options->redis_host.empty()) {
        scoof::redis::RedisOptions redis;
        redis.client_name = "scoof_recorder";
        redis.username = from_environment("SCOOF_REDIS_USER", redis.username);
        redis.password = from_environment("SCOOF_REDIS_PASSWORD", "");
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
            {"venue", options->venue},
            {"instruments", std::move(instruments)},
            {"data", std::move(data)},
            {"out", options->out.string()},
            {"period_minutes", std::to_string(options->period.count())},
        };
        log.info(std::format("writing how the recording goes to Redis at {}:{}, under {}:", options->redis_host, options->redis_port, options->redis_prefix));
    }
    recorder::MarketRecorder market({.directory = options->out, .period = options->period});
    return bybit ? record_bybit(context, market, plan, log, monitoring) : record_okx(context, market, plan, log, monitoring);
}
