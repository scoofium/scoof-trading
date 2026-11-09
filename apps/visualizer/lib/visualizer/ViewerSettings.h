#pragma once

#include <chrono>
#include <filesystem>
#include <optional>

namespace scoof::visualizer {
    // What the viewer shows bars of: those the downloader keeps under `data`, of the days from
    // `from` to `to`, both whole days, UTC, every day there is where one is not given.
    struct ViewerSettings final {
        std::filesystem::path data;
        std::optional<std::chrono::sys_days> from{};
        std::optional<std::chrono::sys_days> to{};
    };
}
