#include "visualizer/options/LayoutFile.h"

namespace scoof::visualizer {
    namespace {
        [[nodiscard]]
        std::optional<std::filesystem::path> path_of(const cli::EnvLookup& env, const char* name) {
            return cli::environment_value(env, name).transform([](const std::string& value) { return std::filesystem::path(value); });
        }
    }

    std::optional<std::filesystem::path> default_layout_file(const cli::EnvLookup& env) {
#if defined(_WIN32)
        auto config = path_of(env, "APPDATA");
#else
        auto config = path_of(env, "XDG_CONFIG_HOME");
        if (!config) {
            if (const auto home = path_of(env, "HOME")) {
                config = *home / ".config";
            }
        }
#endif
        if (!config) {
            return std::nullopt;
        }
        return *config / "scoof" / "visualizer.ini";
    }

    std::optional<std::filesystem::path> default_layout_file() {
        return default_layout_file(cli::process_environment());
    }
}
