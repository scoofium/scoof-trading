#pragma once

namespace scoof::ui {
    // A size on the screen, in pixels. Where something takes a size, zero or less in a
    // dimension is what is left of the window's in it.
    struct Size final {
        float width = 0.0f;
        float height = 0.0f;

        friend bool operator==(const Size&, const Size&) = default;
    };
}
