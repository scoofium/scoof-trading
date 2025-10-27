#pragma once

#include <chrono>
#include <optional>
#include <string>

namespace core::timestamp {
    std::chrono::milliseconds timestamp_ms() noexcept;

    std::string get_current_time_iso();

    std::string get_current_time_iso(const char* pattern);

    std::string timestamp_to_string(std::chrono::seconds timestamp);

    std::optional<std::chrono::milliseconds> parse_timerange(const std::string &timerange);

    [[nodiscard]]
    std::optional<std::chrono::seconds> string_to_timestamp(std::string_view timestamp);
}