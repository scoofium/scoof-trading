#pragma once

#include <algorithm>
#include <chrono>
#include <concepts>
#include <expected>
#include <format>
#include <ranges>
#include <string>
#include <string_view>
#include <vector>

#include "cli/OptionError.h"
#include "tools/str/WholeNumber.h"
#include "tools/time/DayText.h"

namespace scoof::cli {
    // The values options take, read as every program here reads them, each error naming the
    // option, `name`, and what it takes, `what`, as "--out: a directory, not nothing".

    // That `value` is not what `name` takes, which is `what`.
    [[nodiscard]]
    inline OptionError invalid(const std::string_view name, const std::string_view value, const std::string_view what) {
        return OptionError{OptionErrc::invalid_value, std::format("{} {}: {}", name, value, what)};
    }

    // `value`, which must not be empty: a directory, a file, a name.
    [[nodiscard]]
    inline std::expected<std::string_view, OptionError> non_empty(const std::string_view name, const std::string_view value, const std::string_view what) {
        if (value.empty()) {
            return std::unexpected(OptionError{OptionErrc::invalid_value, std::format("{}: {}, not nothing", name, what)});
        }
        return value;
    }

    // `value` as a whole number from `least` to `most`, as "--period 60".
    template<std::integral N>
    [[nodiscard]]
    std::expected<N, OptionError> whole(const std::string_view name, const std::string_view value, const std::string_view what, const N least, const N most) {
        const auto number = whole_number<N>(value);
        if (!number || *number < least || *number > most) {
            return std::unexpected(invalid(name, value, what));
        }
        return *number;
    }

    // `value` as a day, as 2026-10-01, UTC.
    [[nodiscard]]
    inline std::expected<std::chrono::sys_days, OptionError> day(const std::string_view name, const std::string_view value) {
        const auto parsed = parse_day(value);
        if (!parsed) {
            return std::unexpected(invalid(name, value, "a day, as 2026-10-01"));
        }
        return *parsed;
    }

    // The parts of `value`, comma separated, in order, none empty, as "trades,quotes"; there must
    // be one at least. Their views are of `value`.
    [[nodiscard]]
    inline std::expected<std::vector<std::string_view>, OptionError> list(const std::string_view name, const std::string_view value, const std::string_view what) {
        std::vector<std::string_view> parts;
        // Splitting nothing gives no parts, rather than an empty one: refused below, all the same.
        for (const auto part: std::views::split(value, ',')) {
            const std::string_view text(part.begin(), part.end());
            if (text.empty()) {
                return std::unexpected(invalid(name, value, std::format("{}, comma separated, none empty", what)));
            }
            parts.push_back(text);
        }
        if (parts.empty()) {
            return std::unexpected(OptionError{OptionErrc::invalid_value, std::format("{}: {}, not nothing", name, what)});
        }
        return parts;
    }

    // Adds `value` of an option given again for each, as "--instrument", to `values`: refused
    // when empty, or given already.
    [[nodiscard]]
    inline std::expected<void, OptionError> add_once(std::vector<std::string>& values, const std::string_view name, const std::string_view value, const std::string_view what) {
        if (const auto given = non_empty(name, value, what); !given) {
            return std::unexpected(given.error());
        }
        if (std::ranges::contains(values, value)) {
            return std::unexpected(OptionError{OptionErrc::conflict, std::format("{} {}: given already", name, value)});
        }
        values.emplace_back(value);
        return {};
    }
}
