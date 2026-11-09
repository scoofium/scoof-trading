#pragma once

#include <filesystem>
#include <optional>

namespace scoof::ui {
    // How a UiContext is set up.
    struct ContextOptions final {
        // Where ImGui keeps the places and sizes of its windows between runs, read when the
        // first frame begins and written as they change; none to keep nothing, as tests do.
        std::optional<std::filesystem::path> settings_file{};
        // Whether windows can be docked into one another and into a dockspace().
        bool docking = true;
    };
}
