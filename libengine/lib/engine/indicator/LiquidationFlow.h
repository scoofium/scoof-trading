#pragma once

#include <chrono>
#include <cstddef>
#include <vector>

#include "engine/indicator/Indicator.h"
#include "engine/indicator/LiquidationFlowValue.h"
#include "model/domain/Timestamp.h"
#include "model/liquidation/Liquidation.h"
#include "model/position/PositionSide.h"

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

        explicit LiquidationFlow(std::chrono::milliseconds window, std::size_t capacity = 256);

        void update(const Liquidation& liquidation) noexcept;

        // Forgets what is older than the window before `now`.
        void expire(VenueTime now) noexcept;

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
        void add(const Kept& kept, int sign) noexcept;

        void take_out(std::size_t index) noexcept;

        std::chrono::milliseconds _window;
        std::size_t _capacity;
        std::vector<Kept> _kept; // in the order of their times
        LiquidationFlowValue _value;
    };

    static_assert(Indicator<LiquidationFlow>);
}
