#pragma once

#include <cstddef>

#include "indicator/Averages.h"
#include "indicator/Indicator.h"

namespace scoof::indicator {
    // The moving average convergence divergence: the fast EMA less the slow one, its signal
    // line, an EMA of it, and the histogram, the MACD less its signal.
    struct MacdValue final {
        double macd = 0.0;
        double signal = 0.0;
        double histogram = 0.0;

        friend constexpr bool operator==(const MacdValue&, const MacdValue&) noexcept = default;
    };

    // MACD of a fast and a slow EMA of the inputs, e.g. Macd(12, 26, 9). Both EMAs start at
    // the first input; the signal line starts once the slow one is ready, and is ready after
    // `signal` MACD values more: slow + signal - 1 inputs in all.
    class Macd final {
    public:
        using Input = double;
        using Output = MacdValue;

        Macd(const std::size_t fast, const std::size_t slow, const std::size_t signal):
            _fast(fast),
            _slow(slow),
            _signal(signal) {}

        void update(const double input) noexcept {
            _fast.update(input);
            _slow.update(input);
            if (!_fast.ready() || !_slow.ready()) {
                return;
            }
            const double macd = _fast.value() - _slow.value();
            _signal.update(macd);
            _value = MacdValue{.macd = macd, .signal = _signal.value(), .histogram = macd - _signal.value()};
        }

        void reset() noexcept {
            _fast.reset();
            _slow.reset();
            _signal.reset();
            _value = MacdValue{};
        }

        [[nodiscard]]
        bool ready() const noexcept {
            return _signal.ready();
        }

        [[nodiscard]]
        const MacdValue& value() const noexcept {
            return _value;
        }

    private:
        Ema _fast;
        Ema _slow;
        Ema _signal;
        MacdValue _value{};
    };

    static_assert(Indicator<Macd>);
}
