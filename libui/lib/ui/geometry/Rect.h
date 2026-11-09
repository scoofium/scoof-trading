#pragma once

namespace scoof::ui {
    // A rectangle on the screen, in pixels, from its top left corner.
    struct Rect final {
        float x = 0.0f;
        float y = 0.0f;
        float width = 0.0f;
        float height = 0.0f;

        [[nodiscard]]
        constexpr float right() const noexcept {
            return x + width;
        }

        [[nodiscard]]
        constexpr float bottom() const noexcept {
            return y + height;
        }

        friend bool operator==(const Rect&, const Rect&) = default;
    };
}
