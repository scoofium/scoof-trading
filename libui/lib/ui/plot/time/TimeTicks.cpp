#include "ui/plot/time/TimeTicks.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <format>
#include <string_view>

namespace scoof::ui {
    namespace {
        using std::chrono::days;
        using std::chrono::seconds;
        using std::chrono::sys_days;
        using std::chrono::sys_seconds;

        enum class Unit { seconds, days, months, years };

        // A step of the ladder: so many of a unit, and about how long it is, to compare.
        struct Step final {
            Unit unit;
            int count;
            double length; // seconds, months and years at their average

            constexpr Step(const Unit of, const int n):
                unit(of),
                count(n),
                length(of == Unit::seconds ? n
                       : of == Unit::days  ? n * 86400.0
                       : of == Unit::months ? n * 2629746.0  // a twelfth of a Gregorian year
                                            : n * 31556952.0) {}
        };

        constexpr std::array STEPS{
            Step(Unit::seconds, 60), Step(Unit::seconds, 120), Step(Unit::seconds, 300), Step(Unit::seconds, 600), Step(Unit::seconds, 900),
            Step(Unit::seconds, 1800), Step(Unit::seconds, 3600), Step(Unit::seconds, 7200), Step(Unit::seconds, 10800), Step(Unit::seconds, 14400),
            Step(Unit::seconds, 21600), Step(Unit::seconds, 43200), Step(Unit::days, 1), Step(Unit::days, 2), Step(Unit::days, 3), Step(Unit::days, 5),
            Step(Unit::days, 10), Step(Unit::days, 15), Step(Unit::months, 1), Step(Unit::months, 2), Step(Unit::months, 3), Step(Unit::months, 6),
            Step(Unit::years, 1), Step(Unit::years, 2), Step(Unit::years, 5), Step(Unit::years, 10), Step(Unit::years, 20), Step(Unit::years, 50),
            Step(Unit::years, 100), Step(Unit::years, 200), Step(Unit::years, 500), Step(Unit::years, 1000),
        };

        constexpr std::array<std::string_view, 12> MONTHS{"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};

        std::string_view month_name(const std::chrono::year_month_day& date) {
            return MONTHS[static_cast<unsigned>(date.month()) - 1];
        }

        // What a tick at `at`, of a step of `unit`, says.
        std::string label_of(const sys_seconds at, const Unit unit) {
            const sys_days day = std::chrono::floor<days>(at);
            const std::chrono::year_month_day date(day);
            const bool midnight = at == sys_seconds(day);
            if (midnight && date.month() == std::chrono::January && date.day() == std::chrono::day(1)) {
                return std::format("{}", static_cast<int>(date.year()));
            }
            switch (unit) {
                case Unit::seconds:
                    return midnight ? std::format("{} {}", month_name(date), static_cast<unsigned>(date.day())) : std::format("{:%H:%M}", at);
                case Unit::days:
                    return date.day() == std::chrono::day(1) ? std::string(month_name(date)) : std::format("{}", static_cast<unsigned>(date.day()));
                case Unit::months:
                    return std::string(month_name(date));
                case Unit::years:
                    return std::format("{}", static_cast<int>(date.year()));
            }
            return {};
        }

        void add(std::vector<TimeTick>& ticks, const sys_seconds at, const Unit unit, const double from, const double to) {
            const auto time = static_cast<double>(at.time_since_epoch().count());
            if (time >= from && time <= to) {
                ticks.push_back(TimeTick{.time = time, .label = label_of(at, unit)});
            }
        }
    }

    std::vector<TimeTick> time_ticks(const double from, const double to, const double min_spacing) {
        std::vector<TimeTick> ticks;
        // Past what a std::chrono::year holds, 32767, with room, and of no range, there is
        // nothing to tick.
        constexpr double FURTHEST = 9e11; // some 28 thousand years
        if (!(from < to) || !std::isfinite(min_spacing) || std::abs(from) > FURTHEST || std::abs(to) > FURTHEST) {
            return ticks;
        }
        // A thousand ticks at the most, however close they are asked for.
        const double spacing = std::max(min_spacing, (to - from) / 1000.0);
        const Step* step = &STEPS.back();
        for (const Step& candidate: STEPS) {
            if (candidate.length >= spacing) {
                step = &candidate;
                break;
            }
        }
        const auto first = sys_seconds(seconds(static_cast<long long>(std::floor(from))));
        const auto last = sys_seconds(seconds(static_cast<long long>(std::ceil(to))));
        const sys_days first_day = std::chrono::floor<days>(first);
        const sys_days last_day = std::chrono::floor<days>(last);
        switch (step->unit) {
            case Unit::seconds: {
                const long long n = step->count;
                const long long start = static_cast<long long>(std::ceil(from / static_cast<double>(n))) * n;
                for (long long at = start; static_cast<double>(at) <= to; at += n) {
                    add(ticks, sys_seconds(seconds(at)), Unit::seconds, from, to);
                }
                break;
            }
            case Unit::days: {
                // From the 1st of each month, but none so near the end of one that it would
                // crowd the next month's 1st.
                const unsigned n = static_cast<unsigned>(step->count);
                for (sys_days day = first_day; day <= last_day; day += days(1)) {
                    const std::chrono::year_month_day date(day);
                    const unsigned of_month = static_cast<unsigned>(date.day());
                    const unsigned month_days = static_cast<unsigned>(std::chrono::year_month_day_last(date.year(), std::chrono::month_day_last(date.month())).day());
                    if ((of_month - 1) % n != 0 || (of_month != 1 && 2 * (month_days - of_month + 1) < n)) {
                        continue;
                    }
                    add(ticks, sys_seconds(day), Unit::days, from, to);
                }
                break;
            }
            case Unit::months: {
                const unsigned n = static_cast<unsigned>(step->count);
                const std::chrono::year_month_day start(first_day);
                for (std::chrono::year_month month = start.year() / start.month(); sys_days(month / 1) <= last_day; month += std::chrono::months(1)) {
                    if ((static_cast<unsigned>(month.month()) - 1) % n == 0) {
                        add(ticks, sys_seconds(sys_days(month / 1)), Unit::months, from, to);
                    }
                }
                break;
            }
            case Unit::years: {
                const int n = step->count;
                const int start = static_cast<int>(std::chrono::year_month_day(first_day).year());
                const int end = static_cast<int>(std::chrono::year_month_day(last_day).year());
                for (int year = start + ((n - start % n) % n); year <= end; year += n) {
                    add(ticks, sys_seconds(sys_days(std::chrono::year(year) / 1 / 1)), Unit::years, from, to);
                }
                break;
            }
        }
        return ticks;
    }
}
