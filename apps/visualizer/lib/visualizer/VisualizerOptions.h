#pragma once

#include <expected>
#include <filesystem>
#include <optional>
#include <span>
#include <string_view>

#include "visualizer/BarRequest.h"
#include "visualizer/VisualizerError.h"

namespace scoof::visualizer {
    // What the viewer is asked to show, from its command line.
    struct VisualizerOptions final {
        // What to show: given unless help is asked for.
        std::optional<BarRequest> request{};
        // Where to keep the layout of the windows between runs; default_layout_file() if none.
        std::optional<std::filesystem::path> layout{};
        bool help = false;
    };

    // The options, for a program's usage after its own name.
    inline constexpr std::string_view VISUALIZER_USAGE =
        "  --instrument ID [--data DIR] [--bars SPEC] [--from DAY] [--to DAY] [--layout FILE]\n"
        "  defaults: --data history, --bars 1-MINUTE-LAST, every day there is,\n"
        "            --layout scoof/visualizer.ini of the user's configuration (~/.config, or %APPDATA%)\n"
        "  --instrument: the instrument's id, as BTCUSDT-LINEAR.BYBIT\n"
        "  --data: where the downloader wrote its bars (its --out), a directory of each instrument's under it\n"
        "  --bars: the bars, as the downloader's --bars names them: of a span of time, as 1-MINUTE-LAST\n"
        "  --from, --to: the first and the last day to show, as 2026-10-01, UTC\n"
        "  --layout: where the layout of the windows is kept between runs, made if it is not there";

    // The options `args` give, the program's name not among them. Why not, for an argument it
    // does not know, a value missing or not what its option takes, or no --instrument.
    [[nodiscard]]
    std::expected<VisualizerOptions, VisualizerError> parse_visualizer_options(std::span<const std::string_view> args);
}
