#pragma once

#include <array>
#include <cassert>
#include <charconv>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <format>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>

namespace scoof {
    // What closes a bar: a number of updates, an amount traded, or a span of time.
    enum class BarAggregation: std::uint8_t {
        Tick,   // every `step` updates
        Volume, // every `step` units of the instrument traded
        Value,  // every `step` units of the quote currency traded (price times size)
        Millisecond,
        Second,
        Minute,
        Hour,
        Day,
    };

    // Which price of the updates a bar follows: from quotes, the bid, the ask or their mid;
    // from trades, the last traded price.
    enum class PriceType: std::uint8_t {
        Bid,
        Ask,
        Mid,
        Last,
    };

    // Where bars come from: a venue's own (External), or built here from quotes and trades (Internal).
    enum class AggregationSource: std::uint8_t {
        External,
        Internal,
    };

    namespace details {
        inline constexpr std::array<std::string_view, 8> BAR_AGGREGATION_NAMES{"TICK", "VOLUME", "VALUE", "MILLISECOND", "SECOND", "MINUTE", "HOUR", "DAY"};
        inline constexpr std::array<std::string_view, 4> PRICE_TYPE_NAMES{"BID", "ASK", "MID", "LAST"};
        inline constexpr std::array<std::string_view, 2> AGGREGATION_SOURCE_NAMES{"EXTERNAL", "INTERNAL"};

        // The enumerator named `name` in `names`, in the enum's order.
        template<typename E, std::size_t N>
        constexpr std::optional<E> parse_enum(const std::array<std::string_view, N>& names, const std::string_view name) noexcept {
            for (std::size_t i = 0; i < N; ++i) {
                if (names[i] == name) {
                    return static_cast<E>(i);
                }
            }
            return std::nullopt;
        }

        // The length of one unit of a time aggregation, in milliseconds.
        constexpr std::int64_t unit_ms(const BarAggregation aggregation) noexcept {
            switch (aggregation) {
                case BarAggregation::Millisecond: return 1;
                case BarAggregation::Second: return 1'000;
                case BarAggregation::Minute: return 60'000;
                case BarAggregation::Hour: return 3'600'000;
                case BarAggregation::Day: return 86'400'000;
                default: return 0;
            }
        }
    }

    [[nodiscard]]
    constexpr std::string_view to_string(const BarAggregation aggregation) noexcept {
        return details::BAR_AGGREGATION_NAMES[static_cast<std::size_t>(aggregation)];
    }

    [[nodiscard]]
    constexpr std::string_view to_string(const PriceType price_type) noexcept {
        return details::PRICE_TYPE_NAMES[static_cast<std::size_t>(price_type)];
    }

    [[nodiscard]]
    constexpr std::string_view to_string(const AggregationSource source) noexcept {
        return details::AGGREGATION_SOURCE_NAMES[static_cast<std::size_t>(source)];
    }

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

        // Parses "<step>-<aggregation>-<price type>"; nothing for anything else.
        [[nodiscard]]
        static constexpr std::optional<BarSpecification> from(const std::string_view text) noexcept {
            const auto first = text.find('-');
            const auto second = first == std::string_view::npos ? first : text.find('-', first + 1);
            if (second == std::string_view::npos || text.find('-', second + 1) != std::string_view::npos) {
                return std::nullopt;
            }

            const std::string_view step_text = text.substr(0, first);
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
