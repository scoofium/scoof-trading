#include "Timestamp.h"

#include <chrono>
#include <ctime>
#include <iomanip>

namespace core::timestamp {
    std::size_t timestamp() noexcept {
        return std::time(nullptr);
    }

    std::string get_current_time_iso() {
        return get_current_time_iso("%Y-%m-%dT%H:%M:%SZ");
    }

    std::string get_current_time_iso(const char *pattern) {
        const auto current_time_sec = std::time(nullptr);
        const auto tm_time = std::gmtime(&current_time_sec);
        std::stringstream ss;
        ss << std::put_time(tm_time, pattern);
        return ss.str();
    }

    static int get_time(const std::string& timerange) {
        return std::strtoul(timerange.data(), nullptr, 10);
    }

    std::optional<std::size_t> parse_timerange(const std::string &timerange) {
        if (timerange.empty()) {
            return std::nullopt;
        }

        const auto t = get_time(timerange);
        auto now = std::chrono::system_clock::now();
        switch (timerange.back()) {
            case 's': now -= std::chrono::seconds(t); break;
            case 'm': now -= std::chrono::minutes(t); break;
            case 'h': now -= std::chrono::hours(t); break;
            case 'd': now -= std::chrono::days(t); break;
            case 'y': now -= std::chrono::years(t); break;
            default: return std::nullopt;
        }
        return static_cast<std::size_t>(now.time_since_epoch().count());
    }
}