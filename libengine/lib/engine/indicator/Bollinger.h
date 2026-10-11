#pragma once

#include <cmath>
#include <cstddef>

#include "engine/indicator/BandsValue.h"
#include "engine/indicator/Indicator.h"
#include "engine/indicator/details/RollingStats.h"

namespace scoof::indicator {
    // The bands of the last `period` inputs, the deviation of the population, as John
    // Bollinger takes it, e.g. Bollinger(20, 2.0).
    class Bollinger final {
    public:
        using Input = double;
        using Output = BandsValue;

        Bollinger(const std::size_t period, const double width):
            _stats(period),
            _width(width) {}

        void update(const double input) {
            _stats.push(input);
            const double middle = _stats.mean();
            const double offset = _width * std::sqrt(_stats.variance());
            _value = BandsValue{.upper = middle + offset, .middle = middle, .lower = middle - offset};
        }

        void reset() noexcept {
            _stats.clear();
            _value = BandsValue{};
        }

        [[nodiscard]]
        bool ready() const noexcept {
            return _stats.full();
        }

        [[nodiscard]]
        const BandsValue& value() const noexcept {
            return _value;
        }

    private:
        details::RollingStats _stats;
        double _width;
        BandsValue _value{};
    };

    static_assert(Indicator<Bollinger>);
}
