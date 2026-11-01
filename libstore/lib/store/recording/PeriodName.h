#pragma once

#include <charconv>
#include <chrono>
#include <cstddef>
#include <format>
#include <optional>
#include <string>
#include <string_view>

namespace scoof::store {
    // What the name of a file of one period says: when the period starts, UTC, and which file of
    // it the name is, 0 for the first, 1 for "-1", and so on, as a run after another adds one.
    struct PeriodName final {
        std::chrono::sys_time<std::chrono::minutes> begin;
        unsigned again = 0;

        friend bool operator==(const PeriodName&, const PeriodName&) = default;
        friend auto operator<=>(const PeriodName&, const PeriodName&) = default;
    };

    // The name PeriodFiles gives the file of a period: "<name>_<YYYYMMDD>_<HH>.parquet" for a
    // period of whole hours, "<name>_<YYYYMMDD>_<HHMM>.parquet" for a shorter or odd one, with
    // "-<again>" before ".parquet" for a file after the first of the period. Kept here, beside
    // what reads it back, so that the writer and the backtest that finds its files agree.
    [[nodiscard]]
    inline std::string period_file_name(const std::string_view name, const PeriodName& period, const bool hours) {
        const std::string stem = hours ? std::format("{}_{:%Y%m%d_%H}", name, period.begin) : std::format("{}_{:%Y%m%d_%H%M}", name, period.begin);
        return period.again == 0 ? std::format("{}.parquet", stem) : std::format("{}-{}.parquet", stem, period.again);
    }

    // What `file`, a file's name without its directory, says of its period, if it is one
    // period_file_name() gives of `name`; nothing for any other, a .part among them.
    [[nodiscard]]
    inline std::optional<PeriodName> parse_period_file_name(std::string_view file, const std::string_view name) {
        constexpr std::string_view EXTENSION = ".parquet";
        if (!file.starts_with(name) || !file.ends_with(EXTENSION)) {
            return std::nullopt;
        }
        file.remove_prefix(name.size());
        file.remove_suffix(EXTENSION.size());
        // The digits of `count` characters at the front of `file`, taken off it.
        const auto digits = [&file](const std::size_t count) -> std::optional<unsigned> {
            unsigned value = 0;
            if (file.size() < count) {
                return std::nullopt;
            }
            const auto [end, errc] = std::from_chars(file.data(), file.data() + count, value);
            if (errc != std::errc{} || end != file.data() + count) {
                return std::nullopt;
            }
            file.remove_prefix(count);
            return value;
        };
        const auto separator = [&file](const char c) {
            if (file.empty() || file.front() != c) {
                return false;
            }
            file.remove_prefix(1);
            return true;
        };
        if (!separator('_')) {
            return std::nullopt;
        }
        const auto year = digits(4);
        const auto month = digits(2);
        const auto day = digits(2);
        if (!year || !month || !day || !separator('_')) {
            return std::nullopt;
        }
        const auto hour = digits(2);
        if (!hour) {
            return std::nullopt;
        }
        // The minutes, of a file of a shorter period: whatever follows the hour that is no "-".
        std::optional<unsigned> minute = 0;
        if (!file.empty() && file.front() != '-') {
            minute = digits(2);
        }
        PeriodName period;
        if (separator('-')) {
            const std::size_t count = file.size();
            const auto again = count == 0 ? std::nullopt : digits(count);
            if (!again || *again == 0) {
                return std::nullopt;
            }
            period.again = *again;
        }
        const std::chrono::year_month_day date{std::chrono::year(static_cast<int>(*year)), std::chrono::month(*month), std::chrono::day(*day)};
        if (!minute || !file.empty() || !date.ok() || *hour >= 24 || *minute >= 60) {
            return std::nullopt;
        }
        period.begin = std::chrono::sys_days(date) + std::chrono::hours(*hour) + std::chrono::minutes(*minute);
        return period;
    }
}
