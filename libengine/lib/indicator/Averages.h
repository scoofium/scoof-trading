#pragma once

#include <algorithm>
#include <cstddef>

#include "indicator/Indicator.h"
#include "indicator/details/Windows.h"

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

    // The exponential moving average, of weight 2 / (period + 1) for each new input, started
    // from the simple average of the first `period` inputs, as TA-Lib does: ready from then on.
    class Ema final {
    public:
        using Input = double;
        using Output = double;

        explicit Ema(const std::size_t period):
            _period(std::max<std::size_t>(period, 1)),
            _alpha(2.0 / (static_cast<double>(_period) + 1.0)) {}

        void update(const double input) noexcept {
            if (_count < _period) {
                // The first period: their simple average.
                ++_count;
                _value += (input - _value) / static_cast<double>(_count);
                return;
            }
            _value += _alpha * (input - _value);
        }

        void reset() noexcept {
            _count = 0;
            _value = 0.0;
        }

        [[nodiscard]]
        bool ready() const noexcept {
            return _count == _period;
        }

        [[nodiscard]]
        const double& value() const noexcept {
            return _value;
        }

        [[nodiscard]]
        std::size_t period() const noexcept {
            return _period;
        }

    private:
        std::size_t _period;
        double _alpha;
        std::size_t _count = 0; // inputs of the first period seen
        double _value = 0.0;
    };

    static_assert(Indicator<Sma>);
    static_assert(Indicator<Ema>);
}
