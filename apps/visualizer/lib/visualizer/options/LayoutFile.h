#pragma once

#include <filesystem>
#include <optional>

#include "cli/Environment.h"

namespace scoof::visualizer {

    // Where the viewer keeps the layout of its windows between runs, unless told another
    // (--layout): visualizer.ini in a "scoof" directory of the user's configuration, which is
    // %APPDATA% on Windows, else $XDG_CONFIG_HOME, else ~/.config. Nothing if the environment
    // names none of them.
    [[nodiscard]]
    std::optional<std::filesystem::path> default_layout_file(const cli::EnvLookup& env);

    // Of the process's own environment.
    [[nodiscard]]
    std::optional<std::filesystem::path> default_layout_file();
}
