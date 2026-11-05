#pragma once

#include <functional>
#include <string_view>

namespace scoof::downloader {
    // Where a download says what it does, on the loop's thread: the program decides where that
    // goes, a test keeps it. Either may be empty, for lines no one reads.
    struct DownloadLog final {
        std::function<void(std::string_view line)> info{};
        // What went wrong, and what looks wrong: a day short of its bars.
        std::function<void(std::string_view line)> error{};
    };
}
