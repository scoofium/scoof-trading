#pragma once

#include <cstdint>

namespace scoof::ui {
    // A key of the keyboard, as libui's widgets take one, for what they do on it; none for no key.
    enum class Key: std::uint8_t {
        none,
        a, b, c, d, e, f, g, h, i, j, k, l, m, n, o, p, q, r, s, t, u, v, w, x, y, z,
        f1, f2, f3, f4, f5, f6, f7, f8, f9, f10, f11, f12,
        home, end, escape, enter, space, tab,
    };
}
