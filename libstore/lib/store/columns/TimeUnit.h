#pragma once

#include <cstdint>
#include <string_view>

#include "tools/str/NameFormatter.h"

namespace scoof::store {
    // The unit of a timestamp column stored as plain integers. A column of Parquet's TIMESTAMP
    // type carries its own unit, and this is not used for it.
    enum class TimeUnit: std::uint8_t {
        seconds,
        milliseconds,
        microseconds,
        nanoseconds,
    };

    // Its name, for describing a file's columns.
    [[nodiscard]]
    constexpr std::string_view to_string(const TimeUnit unit) noexcept {
        switch (unit) {
            case TimeUnit::seconds:      return "seconds";
            case TimeUnit::milliseconds: return "milliseconds";
            case TimeUnit::microseconds: return "microseconds";
            case TimeUnit::nanoseconds:  return "nanoseconds";
        }
        return "?";
    }
}

template<>
struct std::formatter<scoof::store::TimeUnit>: scoof::NameFormatter<scoof::store::TimeUnit> {};
