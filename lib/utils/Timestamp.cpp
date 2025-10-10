#include "Timestamp.h"

#include <chrono>
#include <iomanip>

namespace core::timestamp {
    std::chrono::milliseconds timestamp_ms() noexcept {
        const auto now = std::chrono::system_clock::now();
        return std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch());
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

    static tm* get_tm(const std::size_t milliseconds) {
        const time_t seconds = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::milliseconds(milliseconds)).count();
        return localtime(&seconds);
    }

    std::string timestamp_to_string(const std::chrono::milliseconds timestamp) {
        const auto tm = get_tm(timestamp.count());
        std::stringstream ss;
        ss << std::put_time(tm, "%Y-%m-%dT%H:%M:%SZ");
        return ss.str();
    }

    static long get_time(const std::string& timerange) {
        return std::strtol(timerange.data(), nullptr, 10);
    }

    std::optional<std::chrono::milliseconds> parse_timerange(const std::string &timerange) {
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
        return std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch());
    }
}