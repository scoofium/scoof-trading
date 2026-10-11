#pragma once

#include <algorithm>
#include <cstddef>
#include <optional>

#include "engine/indicator/Indicator.h"

namespace scoof::indicator {
    // Wilder's relative strength index, from 0 to 100: the share of the average gain in the
    // average move over `period` changes. The averages start as the simple ones of the first
    // `period` changes, then are smoothed by Wilder's method, each new change weighing
    // 1 / period, as TA-Lib does; ready after period + 1 inputs. 50 while nothing moves.
    class Rsi final {
    public:
        using Input = double;
        using Output = double;

        explicit Rsi(const std::size_t period):
            _period(std::max<std::size_t>(period, 1)) {}

        void update(const double input) noexcept {
            if (!_last) {
                _last = input;
                return;
            }
            const double change = input - *_last;
            _last = input;
            const double gain = std::max(change, 0.0);
            const double loss = std::max(-change, 0.0);
            const double period = static_cast<double>(_period);
            if (_changes < _period) {
                ++_changes;
                _gain += gain / period;
                _loss += loss / period;
                if (_changes < _period) {
                    return;
                }
            } else {
                _gain = (_gain * (period - 1.0) + gain) / period;
                _loss = (_loss * (period - 1.0) + loss) / period;
            }
            const double moved = _gain + _loss;
            _value = moved == 0.0 ? 50.0 : 100.0 * _gain / moved;
        }

        void reset() noexcept {
            _last.reset();
            _changes = 0;
            _gain = 0.0;
            _loss = 0.0;
            _value = 50.0;
        }

        [[nodiscard]]
        bool ready() const noexcept {
            return _changes == _period;
        }

        [[nodiscard]]
        const double& value() const noexcept {
            return _value;
        }

    private:
        std::size_t _period;
        std::optional<double> _last;
        std::size_t _changes = 0; // of the first period seen
        double _gain = 0.0;       // the average gain
        double _loss = 0.0;       // the average loss, above zero
        double _value = 50.0;
    };

    static_assert(Indicator<Rsi>);
}
