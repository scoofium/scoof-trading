#pragma once

#include <chrono>
#include <filesystem>

#include "store/writer/AsyncRecorderOptions.h"

namespace scoof::collector {
    struct MarketCollectorConfig final {
        // Where the files go: a directory of each instrument's under it, made when first written.
        std::filesystem::path directory;
        // How long each file covers: a whole number of minutes that divides a day.
        std::chrono::minutes period = std::chrono::hours(1);
        // The queue and the thread the files are written from.
        store::AsyncRecorderOptions async{};
    };
}
