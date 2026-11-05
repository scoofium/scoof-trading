#pragma once

#include <string>

#include "downloader/DownloaderErrc.h"

namespace scoof::downloader {
    // Why the downloader cannot be set up as asked, or cannot keep what it fetched: the option
    // and what is wrong with its value, or the file and what went wrong writing it.
    struct DownloaderError final {
        DownloaderErrc errc = DownloaderErrc::invalid_value;
        std::string detail; // for people
    };
}
