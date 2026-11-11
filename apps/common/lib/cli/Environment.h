#pragma once

#include <functional>
#include <optional>
#include <string>

namespace scoof::cli {
    // What a variable of the environment is, nothing or empty when it is not set: std::getenv,
    // unless a test's.
    using EnvLookup = std::function<const char*(const char* name)>;

    // The process's own environment.
    [[nodiscard]]
    EnvLookup process_environment();

    // The value of the variable `name`, nothing when it is not set, or set to nothing.
    [[nodiscard]]
    std::optional<std::string> environment_value(const EnvLookup& env, const char* name);
}
