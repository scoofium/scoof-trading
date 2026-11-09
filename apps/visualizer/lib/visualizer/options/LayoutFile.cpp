#include "visualizer/options/LayoutFile.h"

#include <cstdlib>

namespace scoof::visualizer {
    namespace {
        std::optional<std::filesystem::path> path_of(const EnvLookup& env, const char* name) {
            const char* value = env(name);
            if (value == nullptr || *value == '\0') {
                return std::nullopt;
            }
            return std::filesystem::path(value);
        }
    }

    std::optional<std::filesystem::path> default_layout_file(const EnvLookup& env) {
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
        return default_layout_file([](const char* name) { return std::getenv(name); });
    }
}
