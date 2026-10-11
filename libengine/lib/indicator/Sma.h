#pragma once

#include <cstddef>

#include "indicator/Indicator.h"
#include "indicator/details/RollingStats.h"

namespace scoof::indicator {
    // The simple moving average: the mean of the last `period` inputs.
    class Sma final {
    public:
        using Input = double;
        using Output = double;

        explicit Sma(const std::size_t period):
            _stats(period) {}

        void update(const double input) {
            _stats.push(input);
            _value = _stats.mean();
        }

        void reset() noexcept {
            _stats.clear();
            _value = 0.0;
        }

        [[nodiscard]]
        bool ready() const noexcept {
            return _stats.full();
        }

        [[nodiscard]]
        const double& value() const noexcept {
            return _value;
        }

    private:
        details::RollingStats _stats;
        double _value = 0.0;
    };

    static_assert(Indicator<Sma>);
}
