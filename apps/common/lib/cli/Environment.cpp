#include "cli/Environment.h"

#include <cstdlib>

namespace scoof::cli {
    EnvLookup process_environment() {
        return [](const char* name) { return std::getenv(name); };
    }

    std::optional<std::string> environment_value(const EnvLookup& env, const char* name) {
        const char* value = env ? env(name) : nullptr;
        if (value == nullptr || *value == '\0') {
            return std::nullopt;
        }
        return std::string(value);
    }
}
