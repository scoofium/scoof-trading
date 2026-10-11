#pragma once

#include <cassert>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <format>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>

#include "model/bar/BarAggregation.h"
#include "model/bar/ParseEnum.h"
#include "model/bar/PriceType.h"

namespace scoof {
    // How bars are made: a step of an aggregation, following one price type, written
    // "<step>-<aggregation>-<price type>", e.g. "1-MINUTE-LAST" or "100-TICK-MID".
    class BarSpecification final {
    public:
        // Nothing for a step of zero, or a time span too long to count in milliseconds.
        [[nodiscard]]
        static constexpr std::optional<BarSpecification> from(const std::uint64_t step, const BarAggregation aggregation, const PriceType price_type) noexcept {
            if (step == 0) {
                return std::nullopt;
            }
            if (const auto unit = details::unit_ms(aggregation); unit != 0 && step > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max() / unit)) {
                return std::nullopt;
            }
            return BarSpecification(step, aggregation, price_type);
        }

        // Parses "<step>-<aggregation>-<price type>"; nothing for anything else, including a
        // step with leading zeros, which to_string() would not write back: bar types are keyed
        // by their written form, and "01-MINUTE-LAST" would be a second key for the same bars.
        [[nodiscard]]
        static constexpr std::optional<BarSpecification> from(const std::string_view text) noexcept {
            const auto first = text.find('-');
            const auto second = first == std::string_view::npos ? first : text.find('-', first + 1);
            if (second == std::string_view::npos || text.find('-', second + 1) != std::string_view::npos) {
                return std::nullopt;
            }

            const std::string_view step_text = text.substr(0, first);
            if (step_text.starts_with('0')) {
                return std::nullopt;
            }
            std::uint64_t step = 0;
            const auto [end, error] = std::from_chars(step_text.data(), step_text.data() + step_text.size(), step);
            if (error != std::errc{} || end != step_text.data() + step_text.size()) {
                return std::nullopt;
            }

            const auto aggregation = details::parse_enum<BarAggregation>(details::BAR_AGGREGATION_NAMES, text.substr(first + 1, second - first - 1));
            const auto price_type = details::parse_enum<PriceType>(details::PRICE_TYPE_NAMES, text.substr(second + 1));
            if (!aggregation || !price_type) {
                return std::nullopt;
            }
            return from(step, *aggregation, *price_type);
        }

        [[nodiscard]]
        constexpr std::uint64_t step() const noexcept {
            return _step;
        }

        [[nodiscard]]
        constexpr BarAggregation aggregation() const noexcept {
            return _aggregation;
        }

        [[nodiscard]]
        constexpr PriceType price_type() const noexcept {
            return _price_type;
        }

        // Whether bars close after a span of time rather than an amount of updates or trading.
        [[nodiscard]]
        constexpr bool is_time_aggregated() const noexcept {
            return details::unit_ms(_aggregation) != 0;
        }

        // The span of a time-aggregated bar.
        [[nodiscard]]
        constexpr std::chrono::milliseconds interval() const noexcept {
            assert(is_time_aggregated() && "only time-aggregated bars have an interval");
            return std::chrono::milliseconds(static_cast<std::int64_t>(_step) * details::unit_ms(_aggregation));
        }

        [[nodiscard]]
        std::string to_string() const {
            return std::format("{}-{}-{}", _step, scoof::to_string(_aggregation), scoof::to_string(_price_type));
        }

        friend constexpr bool operator==(const BarSpecification&, const BarSpecification&) noexcept = default;

    private:
        constexpr BarSpecification(const std::uint64_t step, const BarAggregation aggregation, const PriceType price_type) noexcept:
            _step(step),
            _aggregation(aggregation),
            _price_type(price_type) {}

        std::uint64_t _step;
        BarAggregation _aggregation;
        PriceType _price_type;
    };
}
