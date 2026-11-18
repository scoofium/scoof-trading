#include "engine/indicator/Crossover.h"

namespace scoof::indicator {
    void Crossover::update(const Pair& input) noexcept {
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
}
