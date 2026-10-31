#pragma once

#include <chrono>
#include <filesystem>
#include <string>

namespace scoof::store {
    // Where a writer that starts a new file each period puts them, and how often.
    struct RotationOptions final {
        // Made if it is not there.
        std::filesystem::path directory;
        // What every file's name starts with, e.g. "SOLUSDT_trades": the period's start, UTC,
        // follows, as "SOLUSDT_trades_20261007_00.parquet" for an hour's.
        std::string name;
        // How long each file covers, from the start of a day on: a whole number of minutes
        // that divides a day. A period of whole hours names its files to the hour, a shorter
        // or odd one to the minute.
        std::chrono::minutes period = std::chrono::hours(1);
    };
}
