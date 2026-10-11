#pragma once

namespace scoof::indicator {
    // A pair of values to compare, such as a fast and a slow average.
    struct Pair final {
        double first = 0.0;
        double second = 0.0;
    };
}
