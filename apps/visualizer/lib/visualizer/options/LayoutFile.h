#pragma once

#include <filesystem>
#include <functional>
#include <optional>

namespace scoof::visualizer {
    // What a variable of the environment is, nothing or empty when it is not set.
    using EnvLookup = std::function<const char*(const char* name)>;

    // Where the viewer keeps the layout of its windows between runs, unless told another
    // (--layout): visualizer.ini in a "scoof" directory of the user's configuration, which is
    // %APPDATA% on Windows, else $XDG_CONFIG_HOME, else ~/.config. Nothing if the environment
    // names none of them.
    [[nodiscard]]
    std::optional<std::filesystem::path> default_layout_file(const EnvLookup& env);

    // Of the process's own environment.
    [[nodiscard]]
    std::optional<std::filesystem::path> default_layout_file();
}
