#pragma once

#include <chrono>

namespace scoof::downloader {
    // How a download goes about it when things go wrong.
    struct DownloadConfig final {
        // How many times a request for a day is tried again when it fails.
        unsigned retries = 5;
        // How long to wait before the first of those; twice as long before each next.
        std::chrono::milliseconds retry_wait = std::chrono::seconds(1);
        // The longest to wait, however many have failed.
        std::chrono::milliseconds longest_wait = std::chrono::minutes(1);
        // How many days given up on in a row end the download: what fails that often is not
        // those days, but the venue or the disk, and every other day would only wait for it too.
        unsigned give_up_after = 3;
        // How often to look whether the feed has loaded its instruments.
        std::chrono::milliseconds ready_poll = std::chrono::milliseconds(100);
    };
}
