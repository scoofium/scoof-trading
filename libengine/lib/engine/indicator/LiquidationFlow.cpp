#include "engine/indicator/LiquidationFlow.h"

#include <algorithm>

#include "tools/decimal/FixedDouble.h"

namespace scoof::indicator {
    LiquidationFlow::LiquidationFlow(const std::chrono::milliseconds window, const std::size_t capacity):
        _window(window),
        _capacity(std::max<std::size_t>(capacity, 1)) {
        _kept.reserve(_capacity);
    }

    void LiquidationFlow::update(const Liquidation& liquidation) noexcept {
        if (_kept.size() == _capacity) {
            take_out(0);
        }
        const Kept kept{.ts = liquidation.ts_venue(), .size = to_double(liquidation.size()), .side = liquidation.side()};
        const auto at = std::ranges::upper_bound(_kept, kept.ts, {}, &Kept::ts);
        static_cast<void>(_kept.insert(at, kept)); // within capacity, reserved: no allocation
        add(kept, 1);
        expire(_kept.back().ts);
    }

    void LiquidationFlow::expire(const VenueTime now) noexcept {
        const auto since = now - _window;
        std::size_t gone = 0;
        while (gone < _kept.size() && _kept[gone].ts < since) {
            add(_kept[gone], -1);
            ++gone;
        }
        static_cast<void>(_kept.erase(_kept.begin(), _kept.begin() + static_cast<std::ptrdiff_t>(gone)));
    }

    void LiquidationFlow::add(const Kept& kept, const int sign) noexcept {
        const bool longs = kept.side == PositionSide::Long;
        double& size = longs ? _value.longs : _value.shorts;
        std::size_t& count = longs ? _value.long_count : _value.short_count;
        size = std::max(0.0, size + sign * kept.size);
        count = sign > 0 ? count + 1 : count - 1;
        if (count == 0) {
            size = 0.0; // exact again once empty
        }
    }

    void LiquidationFlow::take_out(const std::size_t index) noexcept {
        add(_kept[index], -1);
        static_cast<void>(_kept.erase(_kept.begin() + static_cast<std::ptrdiff_t>(index)));
    }
}
