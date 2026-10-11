#pragma once

#include <cstdint>
#include <optional>

#include "engine/indicator/Cross.h"
#include "engine/indicator/Indicator.h"
#include "engine/indicator/Pair.h"

namespace scoof::indicator {
    // When the first of a pair of series crosses the second: an event, given by value() for
    // the update that made it and none for the others. Touching the second and going back is
    // no cross: the first must end on the other side of where it last was apart from it.
    class Crossover final {
    public:
        using Input = Pair;
        using Output = std::optional<Cross>;

        void update(const Pair& input) noexcept {
            _value.reset();
            _ready = true;
            if (input.first == input.second) {
                return;
            }
            const Side side = input.first > input.second ? Side::Above : Side::Below;
            if (_side && *_side != side) {
                _value = side == Side::Above ? Cross::Above : Cross::Below;
            }
            _side = side;
        }

        void reset() noexcept {
            _side.reset();
            _value.reset();
            _ready = false;
        }

        // From the first input on.
        [[nodiscard]]
        bool ready() const noexcept {
            return _ready;
        }

        [[nodiscard]]
        const std::optional<Cross>& value() const noexcept {
            return _value;
        }

    private:
        enum class Side: std::uint8_t {
            Above,
            Below,
        };

        std::optional<Side> _side; // where the first last was, apart from the second
        std::optional<Cross> _value;
        bool _ready = false;
    };

    static_assert(Indicator<Crossover>);
}
