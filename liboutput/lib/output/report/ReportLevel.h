#pragma once

#include <cstdint>
#include <string_view>

#include "tools/str/NameFormatter.h"

namespace scoof::output {
    // How much a line of a run's report matters, least first.
    enum class ReportLevel: std::uint8_t {
        detail, // what happens all the time: each bar a strategy takes
        info,   // what a run is told of once, or seldom: its orders, its positions, its summary
        error,  // what went wrong
    };

    // Its name, for a reporter that marks each line with its level.
    [[nodiscard]]
    constexpr std::string_view to_string(const ReportLevel level) noexcept {
        switch (level) {
            case ReportLevel::detail: return "detail";
            case ReportLevel::info:   return "info";
            case ReportLevel::error:  return "error";
        }
        return "?";
    }
}

template<>
struct std::formatter<scoof::output::ReportLevel>: scoof::NameFormatter<scoof::output::ReportLevel> {};
