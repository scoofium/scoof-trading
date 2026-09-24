#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <ratio>
#include <string_view>
#include <type_traits>

#include "Integer.h"

// UTCTimestamp: YYYYMMDD-HH:MM:SS with an optional fraction of one to nine digits.
namespace scoof::fix {
    using Timestamp = std::chrono::sys_time<std::chrono::nanoseconds>;

    // Only the years 1678-2261 fit, as that is all nanoseconds since the epoch can hold.
    [[nodiscard]]
    constexpr std::optional<Timestamp> parse_timestamp(const std::string_view text) noexcept {
        constexpr std::size_t whole_size = 17;
        if (text.size() < whole_size) {
            return std::nullopt;
        }

        const char* const s = text.data();
        std::uint32_t year = 0;
        std::uint32_t month = 0;
        std::uint32_t day = 0;
        std::uint32_t hour = 0;
        std::uint32_t minute = 0;
        std::uint32_t second = 0;

        if (!read_padded(s, 4, year) || !read_padded(s + 4, 2, month) || !read_padded(s + 6, 2, day)
            || s[8] != '-' || !read_padded(s + 9, 2, hour) || s[11] != ':' || !read_padded(s + 12, 2, minute)
            || s[14] != ':' || !read_padded(s + 15, 2, second)) {
            return std::nullopt;
        }

        // A leap second is spelled 60 on the wire; it folds into the next minute.
        if (hour > 23 || minute > 59 || second > 60) {
            return std::nullopt;
        }

        const std::chrono::year_month_day date{
            std::chrono::year(static_cast<int>(year)),
            std::chrono::month(month),
            std::chrono::day(day)
        };

        if (!date.ok()) {
            return std::nullopt;
        }

        std::uint64_t nanos = 0;
        if (text.size() > whole_size) {
            const std::size_t fraction = text.size() - whole_size - 1;
            if (s[whole_size] != '.' || fraction == 0 || fraction > 9) {
                return std::nullopt;
            }

            for (std::size_t i = whole_size + 1; i < text.size(); ++i) {
                if (!detail::is_digit(s[i])) {
                    return std::nullopt;
                }

                nanos = nanos * 10 + detail::digit_of(s[i]);
            }

            nanos *= detail::POW10_U64[9 - fraction];
        }

        // Summed in 64-bit seconds, as hours and minutes may have a 32-bit rep.
        using Rep = std::chrono::nanoseconds::rep;
        constexpr Rep per_second = 1'000'000'000;
        const std::chrono::sys_seconds midnight = std::chrono::sys_days(date);
        const Rep seconds_since_epoch = static_cast<Rep>(midnight.time_since_epoch().count())
            + static_cast<Rep>(hour) * 3600
            + static_cast<Rep>(minute) * 60
            + static_cast<Rep>(second);

        constexpr Rep lowest = std::numeric_limits<Rep>::min() / per_second + 1;
        constexpr Rep highest = std::numeric_limits<Rep>::max() / per_second - 1;
        if (seconds_since_epoch < lowest || seconds_since_epoch > highest) {
            return std::nullopt;
        }

        return Timestamp(std::chrono::nanoseconds(seconds_since_epoch * per_second + static_cast<Rep>(nanos)));
    }

    // A time is written with as many fraction digits as its duration resolves: 0, 3, 6 or 9.
    template<typename D>
    inline constexpr std::uint32_t TIMESTAMP_FRACTION =
        std::ratio_greater_equal_v<typename D::period, std::ratio<1>> ? 0
        : std::ratio_greater_equal_v<typename D::period, std::milli> ? 3
        : std::ratio_greater_equal_v<typename D::period, std::micro> ? 6
        : 9;

    template<typename D>
    inline constexpr std::size_t TIMESTAMP_SIZE = 17 + (TIMESTAMP_FRACTION<D> == 0 ? 0 : 1 + TIMESTAMP_FRACTION<D>);

    // Returns the end of the written text, or nullptr for a year outside 0000-9999.
    template<typename D>
    constexpr char* write_timestamp(char* out, const std::chrono::sys_time<D> time) noexcept {
        using namespace std::chrono;
        constexpr std::uint32_t fraction = TIMESTAMP_FRACTION<D>;
        using Unit = std::conditional_t<fraction == 0, seconds,
                     std::conditional_t<fraction == 3, milliseconds,
                     std::conditional_t<fraction == 6, microseconds, nanoseconds>>>;

        const sys_time<Unit> truncated = floor<Unit>(time);
        const sys_days date_part = floor<days>(truncated);
        const year_month_day date(date_part);
        const int year = static_cast<int>(date.year());
        if (year < 0 || year > 9999) {
            return nullptr;
        }

        const auto units_of_day = static_cast<std::uint64_t>((truncated - date_part).count());
        const std::uint64_t per_second = detail::POW10_U64[fraction];
        const std::uint64_t second_of_day = units_of_day / per_second;

        out = write_padded(out, static_cast<std::uint64_t>(year), 4);
        out = write_padded(out, static_cast<unsigned>(date.month()), 2);
        out = write_padded(out, static_cast<unsigned>(date.day()), 2);
        *out++ = '-';
        out = write_padded(out, second_of_day / 3600, 2);
        *out++ = ':';
        out = write_padded(out, second_of_day / 60 % 60, 2);
        *out++ = ':';
        out = write_padded(out, second_of_day % 60, 2);

        if constexpr (fraction != 0) {
            *out++ = '.';
            out = write_padded(out, units_of_day % per_second, fraction);
        }

        return out;
    }
}
