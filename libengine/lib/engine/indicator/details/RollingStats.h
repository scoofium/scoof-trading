#pragma once

#include <algorithm>
#include <cstddef>

#include "engine/indicator/details/Ring.h"

// One of the windows indicators keep of their last inputs: each updated in constant time,
// allocating only when made.
namespace scoof::indicator::details {
    // The mean and variance of the last `period` values, by Welford's method, which a value
    // leaving the window updates as stably as one entering it.
    class RollingStats final {
    public:
        explicit RollingStats(const std::size_t period):
            _window(period) {}

        void push(double value);

        void clear() noexcept {
            _window.clear();
            _mean = 0.0;
            _m2 = 0.0;
        }

        // Whether the window holds `period` values.
        [[nodiscard]]
        bool full() const noexcept {
            return _window.full();
        }

        [[nodiscard]]
        double mean() const noexcept {
            return _mean;
        }

        // Of the population, as Bollinger bands take it: the window is all there is.
        [[nodiscard]]
        double variance() const noexcept {
            return _window.size() == 0 ? 0.0 : _m2 / static_cast<double>(_window.size());
        }

    private:
        Ring<double> _window;
        double _mean = 0.0;
        double _m2 = 0.0; // sum of squared deviations from the mean
    };
}
