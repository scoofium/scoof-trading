#include "engine/indicator/Macd.h"

namespace scoof::indicator {
    void Macd::update(const double input) noexcept {
        _fast.update(input);
        _slow.update(input);
        if (!_fast.ready() || !_slow.ready()) {
            return;
        }
        const double macd = _fast.value() - _slow.value();
        _signal.update(macd);
        _value = MacdValue{.macd = macd, .signal = _signal.value(), .histogram = macd - _signal.value()};
    }
}
