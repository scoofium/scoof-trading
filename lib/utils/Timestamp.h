#pragma once

#include <optional>
#include <string>

namespace core::timestamp {
    std::size_t timestamp() noexcept;

    std::string get_current_time_iso();

    std::string get_current_time_iso(const char* pattern);

    std::optional<std::size_t> parse_timerange(const std::string &timerange);
}