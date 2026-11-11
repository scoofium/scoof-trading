#pragma once

#include <chrono>
#include <expected>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "cli/OptionError.h"
#include "cli/Venue.h"
#include "model/bar/BarAggregation.h"
#include "model/bar/BarSpecification.h"
#include "model/bar/PriceType.h"

namespace scoof::downloader {
    // What the downloader is asked to fetch, from its command line.
    struct DownloaderOptions final {
        cli::Venue venue = cli::Venue::bybit;
        // The instruments, by their ids; the venue's default if none is given.
        std::vector<std::string> instruments{};
        // The bars of each, in order, each once.
        std::vector<BarSpecification> bars{*BarSpecification::from(1, BarAggregation::Minute, PriceType::Last)};
        // The first day to fetch, UTC, which must be given unless help is asked for: a venue's
        // history is years long, too much to fetch by default.
        std::chrono::sys_days from{};
        // The last day to fetch, UTC; the last whole day if not given.
        std::optional<std::chrono::sys_days> to{};
        std::filesystem::path out = "history";
        // The least time between two requests to the venue. Waiting for each answer kept a
        // download to 2 or 3 requests a second where this was tried; this is for a machine beside
        // a venue, which could reach what it allows: OKX's older candles are reported to allow
        // 20 requests in 2 seconds.
        std::chrono::milliseconds pace = std::chrono::milliseconds(150);
        // How many times a day's download is tried again when it fails.
        unsigned retries = 5;
        bool help = false;
    };

    // The options, for a program's usage after its own name.
    inline constexpr std::string_view DOWNLOADER_USAGE =
        "  --from DAY [--to DAY] [--venue NAME] [--instrument ID ...] [--bars LIST] [--out DIR] [--pace MS] [--retries N]\n"
        "  defaults: --to the last whole day, --venue bybit, its default instrument, --bars 1-MINUTE-LAST --out history\n"
        "            --pace 150 --retries 5\n"
        "  --from, --to: the first and the last day to fetch, as 2026-10-01, UTC; a day not over yet is not fetched\n"
        "  --instrument, given again, fetches another instrument too\n"
        "  --bars: comma separated, each as 1-MINUTE-LAST: bars of a span of time, of the last price, as the venue has them\n"
        "  --out: a directory of each instrument's under it, a file in it for each day of each bars, as\n"
        "         BTCUSDT-LINEAR.BYBIT/BTCUSDT-LINEAR_bars_1-MINUTE-LAST_20261101_00.parquet; a day with its file is not\n"
        "         fetched again, so that running it again goes on from where it stopped\n"
        "  --pace: the least milliseconds between two requests to the venue, 0 for none\n"
        "  --retries: how many times to try a day again when it fails, waiting longer each time, 0 for never";

    // The options `args` give, the program's name not among them. Why not, for an argument it
    // does not know, a value missing or not what its option takes, or no --from; with --help,
    // only for what cannot be read at all, as nothing is to be downloaded.
    [[nodiscard]]
    std::expected<DownloaderOptions, cli::OptionError> parse_downloader_options(std::span<const std::string_view> args);
}
