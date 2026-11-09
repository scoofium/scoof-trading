#pragma once

namespace scoof::ui {
    // A colour, each part from 0 to 1, opaque unless told otherwise.
    struct Colour final {
        float red = 0.0f;
        float green = 0.0f;
        float blue = 0.0f;
        float alpha = 1.0f;

        friend bool operator==(const Colour&, const Colour&) = default;
    };
}
