#pragma once

#include <chrono>
#include <cstddef>
#include <expected>
#include <string_view>
#include <vector>

#include "downloader/DayDownload.h"
#include "cli/OptionError.h"
#include "downloader/DownloaderOptions.h"
#include "model/domain/InstrumentId.h"

namespace scoof::downloader {
    // What is left to fetch of what the options ask for.
    struct DownloadPlan final {
        // The instruments asked for, read, in their order: what the program checks are its
        // venue's, whether or not any of their days is left to fetch.
        std::vector<InstrumentId> instruments{};
        // By instrument, then bars, each in the order asked for, then oldest day first.
        std::vector<DayDownload> days{};
        // The days asked for that have their file already, and are not fetched again: a file
        // has its name only once it is complete, so that one left by a run stopped midway is
        // none of them.
        std::size_t already = 0;
        // The last day asked for that is over.
        std::chrono::sys_days last{};
    };

    // The plan of `options`, whose instruments are `default_instrument` if they give none, at
    // the day `today`, UTC. Only days already over are planned, as the file of a day not over
    // would have only some of its bars, and would never be fetched again.
    //
    // Why not, if an instrument is no instrument id, or no day asked for is over yet.
    [[nodiscard]]
    std::expected<DownloadPlan, cli::OptionError> plan_download(const DownloaderOptions& options, std::string_view default_instrument, std::chrono::sys_days today);
}
