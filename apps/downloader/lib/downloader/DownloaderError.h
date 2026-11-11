#pragma once

#include <string>

#include "downloader/DownloaderErrc.h"

namespace scoof::downloader {
    // Why the downloader cannot keep what it fetched: the file, and what went wrong writing it.
    struct DownloaderError final {
        DownloaderErrc errc = DownloaderErrc::invalid_value;
        std::string detail; // for people
    };
}
