#pragma once

#include <cstdint>
#include <string_view>

namespace scoof::ui {
    enum class UiErrc: std::uint8_t {
        platform_failed, // the windowing system could not be reached: no display, or GLFW failed
        window_failed,   // no window could be made, or no OpenGL 3.3 context for it
        renderer_failed, // OpenGL lacks what the renderer needs, or ImGui's backends failed
        already_open,    // a window is open already: ImGui's backends drive one at a time
    };

    // In words, for error messages.
    [[nodiscard]]
    constexpr std::string_view to_string(const UiErrc errc) noexcept {
        switch (errc) {
            case UiErrc::platform_failed: return "platform failed";
            case UiErrc::window_failed:   return "window failed";
            case UiErrc::renderer_failed: return "renderer failed";
            case UiErrc::already_open:    return "already open";
        }
        return "?";
    }
}
