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

        void push(const double value) {
            const double mean = _mean;
            if (const auto old = _window.push(value)) {
                // One in, one out: the count stays.
                _mean += (value - *old) / static_cast<double>(_window.size());
                _m2 += (value - *old) * (value - _mean + *old - mean);
            } else {
                _mean += (value - mean) / static_cast<double>(_window.size());
                _m2 += (value - mean) * (value - _mean);
            }
            // Rounding can leave a constant window's sum of squares just below zero.
            _m2 = std::max(_m2, 0.0);
        }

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
