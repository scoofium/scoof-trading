#pragma once

#include <cstddef>
#include <format>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

#include "model/bar/AggregationSource.h"
#include "model/bar/BarSpecification.h"
#include "model/bar/ParseEnum.h"
#include "model/domain/InstrumentId.h"

namespace scoof {
    // Which bars: of an instrument, made to a specification, by a venue or here. Written
    // "<instrument id>-<specification>-<source>", e.g. "BTCUSDT-PERP.BINANCE-1-MINUTE-LAST-EXTERNAL".
    class BarType final {
    public:
        constexpr BarType(const InstrumentId& instrument_id, const BarSpecification& spec, const AggregationSource source = AggregationSource::External) noexcept:
            _instrument_id(instrument_id),
            _spec(spec),
            _source(source) {}

        // Parses the written form. The fields are read from the right, as the instrument id
        // may itself contain '-'.
        [[nodiscard]]
        static constexpr std::optional<BarType> from(const std::string_view text) noexcept {
            // The specification is the three fields before the source, the instrument id all before them.
            std::size_t dash = text.size();
            for (int field = 0; field < 4; ++field) {
                if (dash == 0) {
                    return std::nullopt;
                }
                dash = text.rfind('-', dash - 1);
                if (dash == std::string_view::npos) {
                    return std::nullopt;
                }
            }

            const auto source_dash = text.rfind('-');
            const auto instrument_id = InstrumentId::from(text.substr(0, dash));
            const auto spec = BarSpecification::from(text.substr(dash + 1, source_dash - dash - 1));
            const auto source = details::parse_enum<AggregationSource>(details::AGGREGATION_SOURCE_NAMES, text.substr(source_dash + 1));
            if (!instrument_id || !spec || !source) {
                return std::nullopt;
            }
            return BarType(*instrument_id, *spec, *source);
        }

        [[nodiscard]]
        constexpr const InstrumentId& instrument_id() const noexcept {
            return _instrument_id;
        }

        [[nodiscard]]
        constexpr const BarSpecification& spec() const noexcept {
            return _spec;
        }

        [[nodiscard]]
        constexpr AggregationSource source() const noexcept {
            return _source;
        }

        [[nodiscard]]
        std::string to_string() const {
            return std::format("{}-{}-{}", _instrument_id.value(), _spec.to_string(), scoof::to_string(_source));
        }

        friend constexpr bool operator==(const BarType&, const BarType&) noexcept = default;

    private:
        InstrumentId _instrument_id;
        BarSpecification _spec;
        AggregationSource _source;
    };
}

template<>
struct std::hash<scoof::BarType> {
    [[nodiscard]]
    std::size_t operator()(const scoof::BarType& type) const noexcept {
        const auto& spec = type.spec();
        std::size_t seed = std::hash<scoof::InstrumentId>{}(type.instrument_id());
        // boost::hash_combine's mixing.
        const auto combine = [&seed](const std::size_t value) { seed ^= value + 0x9e3779b97f4a7c15ull + (seed << 6) + (seed >> 2); };
        combine(std::hash<std::uint64_t>{}(spec.step()));
        combine(static_cast<std::size_t>(spec.aggregation()) << 16 | static_cast<std::size_t>(spec.price_type()) << 8 | static_cast<std::size_t>(type.source()));
        return seed;
    }
};
