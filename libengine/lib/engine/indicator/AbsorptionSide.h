#pragma once

#include "model/domain/Price.h"

namespace scoof::indicator {
    // What the best level of one side of a book has taken of the flow against it, within the
    // window, while it held: see Absorption.
    struct AbsorptionSide final {
        Price<> level{0, 0};   // the best price of the side, which the flow meets
        double shown = 0.0;    // displayed there when the first of the flow counted met it; what is displayed now if none has
        double absorbed = 0.0; // aggressive volume traded there within the window
        double refilled = 0.0; // of that, what the level did not lose: put back, or never displayed

        // How many times what it showed the level has taken: above 1, it took more than was
        // displayed and still stands. Zero when nothing was shown.
        [[nodiscard]]
        constexpr double ratio() const noexcept {
            return shown > 0.0 ? absorbed / shown : 0.0;
        }

        friend constexpr bool operator==(const AbsorptionSide&, const AbsorptionSide&) noexcept = default;
    };
}
