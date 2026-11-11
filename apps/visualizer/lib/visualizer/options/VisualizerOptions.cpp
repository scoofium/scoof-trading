#include "visualizer/options/VisualizerOptions.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <format>
#include <optional>
#include <utility>

#include "cli/ArgScanner.h"
#include "cli/OptionValues.h"

namespace scoof::visualizer {
    std::expected<VisualizerOptions, cli::OptionError> parse_visualizer_options(const std::span<const std::string_view> args) {
        constexpr std::string_view VALUED[] = {"--instrument", "--data", "--bars", "--layout", "--from", "--to"};
        VisualizerOptions options;
        ViewerSettings& settings = options.settings;
        bool bars_given = false;
        cli::ArgScanner scanner(args);
        while (const auto arg = scanner.next()) {
            if (*arg == "--help" || *arg == "-h") {
                options.help = true;
                continue;
            }
            // Every other option takes a value.
            if (scanner.operand() || !std::ranges::contains(VALUED, *arg)) {
                return std::unexpected(scanner.unknown());
            }
            const auto value = scanner.value();
            if (!value) {
                return std::unexpected(value.error());
            }
            // Each sets what it reads, or says why it cannot.
            std::expected<void, cli::OptionError> read;
            if (*arg == "--instrument") {
                options.instrument = InstrumentId::from(*value);
                if (!options.instrument) {
                    read = std::unexpected(cli::invalid(*arg, *value, "an instrument id, as BTCUSDT-LINEAR.BYBIT"));
                }
            } else if (*arg == "--data") {
                read = cli::non_empty(*arg, *value, "a directory").transform([&](const std::string_view data) { settings.data = data; });
            } else if (*arg == "--bars") {
                const auto spec = BarSpecification::from(*value);
                if (!spec) {
                    read = std::unexpected(cli::invalid(*arg, *value, "no bars, as 1-MINUTE-LAST"));
                } else if (!spec->is_time_aggregated()) {
                    read = std::unexpected(cli::invalid(*arg, *value, "not of a span of time, as the downloader's are"));
                } else {
                    options.bars = *spec;
                    bars_given = true;
                }
            } else if (*arg == "--layout") {
                read = cli::non_empty(*arg, *value, "a file").transform([&](const std::string_view layout) { options.layout = std::filesystem::path(layout); });
            } else {
                read = cli::day(*arg, *value).transform([&](const std::chrono::sys_days day) { (*arg == "--from" ? settings.from : settings.to) = day; });
            }
            if (!read) {
                return std::unexpected(std::move(read.error()));
            }
        }
        if (options.help) {
            return options;
        }
        // The bars of the instrument shown at once; of no instrument, they would be of nothing.
        if (bars_given && !options.instrument) {
            return std::unexpected(cli::OptionError{cli::OptionErrc::conflict, "--bars: of the --instrument shown at once, which is not given; choose both in the window"});
        }
        if (settings.from && settings.to && *settings.to < *settings.from) {
            return std::unexpected(cli::OptionError{cli::OptionErrc::invalid_value, std::format("--to {:%F} is before --from {:%F}", *settings.to, *settings.from)});
        }
        return options;
    }
}
