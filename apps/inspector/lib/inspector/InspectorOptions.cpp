#include "inspector/InspectorOptions.h"

#include <format>

namespace scoof::inspector {
    std::expected<InspectorOptions, InspectorError> parse_inspector_options(const std::span<const std::string_view> args) {
        InspectorOptions options;
        bool paths_only = false;
        for (const std::string_view arg: args) {
            if (paths_only || !arg.starts_with("-") || arg == "-") {
                options.paths.emplace_back(arg);
            } else if (arg == "--") { // what follows is paths, even those that start with "-"
                paths_only = true;
            } else if (arg == "--help" || arg == "-h") {
                options.help = true;
            } else if (arg == "--columns") {
                options.detail.columns = true;
            } else if (arg == "--raw") {
                options.detail.raw = true;
            } else {
                return std::unexpected(InspectorError{InspectorErrc::unknown_option, std::format("{}: no such option", arg)});
            }
        }
        if (!options.help && options.paths.empty()) {
            return std::unexpected(InspectorError{InspectorErrc::missing_value, "a Parquet file or a directory of them to inspect must be given"});
        }
        return options;
    }
}
