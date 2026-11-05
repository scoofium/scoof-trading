#pragma once

#include <chrono>
#include <cstddef>
#include <optional>

#include "model/bar/BarSpecification.h"

namespace scoof::downloader {
    // How many bars of `bars` open in a whole day, to tell a day that is short of them: nothing
    // when a day does not say, for bars longer than a day, most of whose days have none, or
    // that do not divide one, or that are not of a span of time.
    [[nodiscard]]
    constexpr std::optional<std::size_t> bars_in_a_day(const BarSpecification& bars) noexcept {
        if (!bars.is_time_aggregated()) {
            return std::nullopt;
        }
        constexpr std::chrono::milliseconds DAY = std::chrono::days(1);
        const std::chrono::milliseconds length = bars.interval();
        if (length > DAY || DAY % length != std::chrono::milliseconds::zero()) {
            return std::nullopt;
        }
        return static_cast<std::size_t>(DAY / length);
    }
}
