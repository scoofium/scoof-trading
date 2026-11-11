#include "inspector/InspectorOptions.h"

#include "cli/ArgScanner.h"

namespace scoof::inspector {
    std::expected<InspectorOptions, cli::OptionError> parse_inspector_options(const std::span<const std::string_view> args) {
        InspectorOptions options;
        cli::ArgScanner scanner(args);
        while (const auto arg = scanner.next()) {
            if (scanner.operand()) {
                options.paths.emplace_back(*arg);
            } else if (*arg == "--help" || *arg == "-h") {
                options.help = true;
            } else if (*arg == "--columns") {
                options.detail.columns = true;
            } else if (*arg == "--raw") {
                options.detail.raw = true;
            } else {
                return std::unexpected(scanner.unknown());
            }
        }
        if (!options.help && options.paths.empty()) {
            return std::unexpected(cli::OptionError{cli::OptionErrc::missing_value, "a Parquet file or a directory of them to inspect must be given"});
        }
        return options;
    }
}
