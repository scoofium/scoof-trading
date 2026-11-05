#pragma once

#include <chrono>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>

namespace scoof {
    // The day `text` is, as 2026-10-01, all of it; nothing if it is none.
    [[nodiscard]]
    inline std::optional<std::chrono::sys_days> parse_day(const std::string_view text) {
        std::istringstream in{std::string(text)};
        // Read as a calendar date, and checked, rather than as sys_days: MSVC takes 2026-02-30
        // for sys_days too, as the second of March.
        std::chrono::year_month_day day;
        in >> std::chrono::parse("%F", day);
        if (!in || in.peek() != std::char_traits<char>::eof() || !day.ok()) {
            return std::nullopt;
        }
        return std::chrono::sys_days(day);
    }
}
