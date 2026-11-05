#pragma once

#include <chrono>
#include <filesystem>

#include "model/bar/BarType.h"

namespace scoof::downloader {
    // One day of one instrument's bars to fetch: what a request asks for, and the file it goes to.
    struct DayDownload final {
        BarType bar_type;
        std::chrono::sys_days day;
        std::filesystem::path file;
    };
}
