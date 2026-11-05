#pragma once

#include <cstddef>

namespace scoof::downloader {
    // What became of the days of a plan.
    struct DownloadResult final {
        std::size_t fetched = 0;    // written to their files, among them those below
        std::size_t no_bars = 0;    // of those, the ones of no bars where a day should have some
        std::size_t short_days = 0; // of those, the ones of some bars but fewer than a day has
        std::size_t failed = 0;     // given up on: they have no file
        std::size_t refused = 0;    // of an instrument or bars the venue does not have
        std::size_t left = 0;       // not reached, as the download was stopped

        // Whether every day of the plan has its file now. A day with fewer bars than it should
        // have does: it may be so at the venue, as on the day an instrument was listed.
        [[nodiscard]]
        constexpr bool complete() const noexcept {
            return failed == 0 && refused == 0 && left == 0;
        }
    };
}
