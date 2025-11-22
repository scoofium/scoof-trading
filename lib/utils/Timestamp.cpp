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

    static tm* get_tm(const std::size_t sec) {
        const auto seconds = static_cast<std::time_t>(sec);
        return localtime(&seconds);
    }

    std::string timestamp_to_string(const std::chrono::seconds timestamp) {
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
        switch (timerange.back()) {
            case 's': return std::chrono::seconds(t);
            case 'm': return std::chrono::minutes(t);
            case 'h': return std::chrono::hours(t);
            case 'd': return std::chrono::days(t);
            case 'M': return std::chrono::months(t);
            case 'y': return std::chrono::years(t);
            default: return std::nullopt;
        }
    }

    std::optional<std::chrono::seconds> string_to_timestamp(const std::string_view timestamp) {
        if (timestamp.empty()) {
            return std::nullopt;
        }

        std::tm tm{};
        if (!strptime(timestamp.data(), "%Y-%m-%dT%H:%M:%SZ", &tm)) {
            return std::nullopt;
        }

        const auto time_stamp = mktime(&tm);
        if (time_stamp == static_cast<time_t>(-1)) {
            return std::nullopt;
        }

        return std::chrono::seconds(static_cast<long long>(time_stamp));
    }
}
