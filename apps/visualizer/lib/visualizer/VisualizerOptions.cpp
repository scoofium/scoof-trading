#include "visualizer/VisualizerOptions.h"

#include <chrono>
#include <cstddef>
#include <filesystem>
#include <format>
#include <optional>

#include "tools/time/DayText.h"

namespace scoof::visualizer {
    namespace {
        VisualizerError invalid(const std::string_view option, const std::string_view value, const std::string_view what) {
            return VisualizerError{VisualizerErrc::invalid_value, std::format("{} {}: {}", option, value, what)};
        }
    }

    std::expected<VisualizerOptions, VisualizerError> parse_visualizer_options(const std::span<const std::string_view> args) {
        VisualizerOptions options;
        ViewerSettings& settings = options.settings;
        for (std::size_t i = 0; i < args.size(); ++i) {
            const std::string_view arg = args[i];
            if (arg == "--help" || arg == "-h") {
                options.help = true;
                continue;
            }
            if (i + 1 == args.size()) {
                return std::unexpected(VisualizerError{VisualizerErrc::missing_value, std::format("{} needs a value, or is no option", arg)});
            }
            const std::string_view value = args[++i];
            if (arg == "--instrument") {
                options.instrument = InstrumentId::from(value);
                if (!options.instrument) {
                    return std::unexpected(invalid(arg, value, "an instrument id, as BTCUSDT-LINEAR.BYBIT"));
                }
            } else if (arg == "--data") {
                if (value.empty()) {
                    return std::unexpected(VisualizerError{VisualizerErrc::invalid_value, "--data: a directory, not nothing"});
                }
                settings.data = value;
            } else if (arg == "--bars") {
                const auto spec = BarSpecification::from(value);
                if (!spec) {
                    return std::unexpected(invalid(arg, value, "no bars, as 1-MINUTE-LAST"));
                }
                if (!spec->is_time_aggregated()) {
                    return std::unexpected(invalid(arg, value, "not of a span of time, as the downloader's are"));
                }
                options.bars = *spec;
            } else if (arg == "--layout") {
                if (value.empty()) {
                    return std::unexpected(VisualizerError{VisualizerErrc::invalid_value, "--layout: a file, not nothing"});
                }
                options.layout = std::filesystem::path(value);
            } else if (arg == "--from" || arg == "--to") {
                const auto day = parse_day(value);
                if (!day) {
                    return std::unexpected(invalid(arg, value, "a day, as 2026-10-01"));
                }
                (arg == "--from" ? settings.from : settings.to) = *day;
            } else {
                return std::unexpected(VisualizerError{VisualizerErrc::unknown_option, std::format("{}: no such option", arg)});
            }
        }
        if (settings.from && settings.to && *settings.to < *settings.from) {
            return std::unexpected(VisualizerError{VisualizerErrc::invalid_value, std::format("--to {:%F} is before --from {:%F}", *settings.to, *settings.from)});
        }
        return options;
    }
}
