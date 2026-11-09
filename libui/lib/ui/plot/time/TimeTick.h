#pragma once

#include <string>

namespace scoof::ui {
    // A tick of a time axis: where it is, in seconds since the epoch, and what it says.
    struct TimeTick final {
        double time = 0.0;
        std::string label;

        friend bool operator==(const TimeTick&, const TimeTick&) = default;
    };
}
