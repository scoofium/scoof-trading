#pragma once

#include <expected>
#include <filesystem>
#include <optional>
#include <span>
#include <string_view>

#include "model/bar/BarAggregation.h"
#include "model/bar/BarSpecification.h"
#include "model/bar/PriceType.h"
#include "model/domain/InstrumentId.h"
#include "visualizer/view/ViewerSettings.h"
#include "cli/OptionError.h"

namespace scoof::visualizer {
    // What the viewer is asked to show, from its command line.
    struct VisualizerOptions final {
        // Where the bars are, and of which days.
        ViewerSettings settings{.data = "history"}; // the downloader's --out
        // The bars shown at once, of `bars`; none to choose them in the window.
        std::optional<InstrumentId> instrument{};
        BarSpecification bars = *BarSpecification::from(1, BarAggregation::Minute, PriceType::Last);
        // Where to keep the layout of the windows between runs; default_layout_file() if none.
        std::optional<std::filesystem::path> layout{};
        bool help = false;
    };

    // The options, for a program's usage after its own name.
    inline constexpr std::string_view VISUALIZER_USAGE =
        "  [--data DIR] [--instrument ID] [--bars SPEC] [--from DAY] [--to DAY] [--layout FILE]\n"
        "  defaults: --data history, the instrument chosen in the window, --bars 1-MINUTE-LAST, every day there is,\n"
        "            --layout scoof/visualizer.ini of the user's configuration (~/.config, or %APPDATA%)\n"
        "  --data: where the downloader wrote its bars (its --out), a directory of each instrument's under it;\n"
        "          the window lists every instrument's, to choose from\n"
        "  --instrument: the instrument to show at once, by its id, as BTCUSDT-LINEAR.BYBIT\n"
        "  --bars: its bars, as the downloader's --bars names them: of a span of time, as 1-MINUTE-LAST;\n"
        "          only with --instrument\n"
        "  --from, --to: the first and the last day to show, as 2026-10-01, UTC\n"
        "  --layout: where the layout of the windows is kept between runs, made if it is not there";

    // The options `args` give, the program's name not among them. Why not, for an argument it
    // does not know, a value missing or not what its option takes, or --bars without
    // --instrument; with --help, only for what cannot be read at all, as nothing is to be shown.
    [[nodiscard]]
    std::expected<VisualizerOptions, cli::OptionError> parse_visualizer_options(std::span<const std::string_view> args);
}
