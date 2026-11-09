#pragma once

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <vector>

#include "engine/indicator/Indicator.h"
#include "engine/indicator/LiquidationFlowValue.h"
#include "model/domain/Timestamp.h"
#include "model/liquidation/Liquidation.h"
#include "model/position/PositionSide.h"
#include "tools/decimal/FixedDouble.h"

namespace scoof::indicator {
    // The liquidations of one instrument within the last `window`, by side: how much of the
    // flow at each side of the book was forced. A strategy feeds it from on_liquidation(), and
    // calls expire() as its other data passes, as the window moves on whether or not anything
    // is liquidated.
    //
    // Time is the liquidations' own (ts_venue), so it tells the same live and in a backtest.
    // A liquidation earlier than one given before, as venues push some out of order, takes its
    // place among them. What venues push is a sample, so a value of none means none was pushed.
    //
    // At most `capacity` liquidations are kept: with more than that in a window, the oldest go
    // early. Updates allocate nothing.
    class LiquidationFlow final {
    public:
        using Input = Liquidation;
        using Output = LiquidationFlowValue;

        explicit LiquidationFlow(const std::chrono::milliseconds window, const std::size_t capacity = 256):
            _window(window),
            _capacity(std::max<std::size_t>(capacity, 1)) {
            _kept.reserve(_capacity);
        }

        void update(const Liquidation& liquidation) noexcept {
            if (_kept.size() == _capacity) {
                take_out(0);
            }
            const Kept kept{.ts = liquidation.ts_venue(), .size = to_double(liquidation.size()), .side = liquidation.side()};
            const auto at = std::ranges::upper_bound(_kept, kept.ts, {}, &Kept::ts);
            static_cast<void>(_kept.insert(at, kept)); // within capacity, reserved: no allocation
            add(kept, 1);
            expire(_kept.back().ts);
        }

        // Forgets what is older than the window before `now`.
        void expire(const VenueTime now) noexcept {
            const auto since = now - _window;
            std::size_t gone = 0;
            while (gone < _kept.size() && _kept[gone].ts < since) {
                add(_kept[gone], -1);
                ++gone;
            }
            static_cast<void>(_kept.erase(_kept.begin(), _kept.begin() + static_cast<std::ptrdiff_t>(gone)));
        }

        void reset() noexcept {
            _kept.clear();
            _value = LiquidationFlowValue{};
        }

        // Always: no liquidations is a value too.
        [[nodiscard]]
        bool ready() const noexcept {
            return true;
        }

        [[nodiscard]]
        const LiquidationFlowValue& value() const noexcept {
            return _value;
        }

        [[nodiscard]]
        std::chrono::milliseconds window() const noexcept {
            return _window;
        }

    private:
        struct Kept final {
            VenueTime ts{};
            double size = 0.0;
            PositionSide side = PositionSide::Long;
        };

        // Counts `kept` in, or out with -1. A sum taken out to below zero by rounding is zero.
        void add(const Kept& kept, const int sign) noexcept {
            const bool longs = kept.side == PositionSide::Long;
            double& size = longs ? _value.longs : _value.shorts;
            std::size_t& count = longs ? _value.long_count : _value.short_count;
            size = std::max(0.0, size + sign * kept.size);
            count = sign > 0 ? count + 1 : count - 1;
            if (count == 0) {
                size = 0.0; // exact again once empty
            }
        }

        void take_out(const std::size_t index) noexcept {
            add(_kept[index], -1);
            static_cast<void>(_kept.erase(_kept.begin() + static_cast<std::ptrdiff_t>(index)));
        }

        std::chrono::milliseconds _window;
        std::size_t _capacity;
        std::vector<Kept> _kept; // in the order of their times
        LiquidationFlowValue _value;
    };

    static_assert(Indicator<LiquidationFlow>);
}
