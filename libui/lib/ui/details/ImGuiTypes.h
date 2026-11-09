#pragma once

#include <imgui.h>

#include "ui/geometry/Size.h"
#include "ui/input/Key.h"
#include "ui/layout/Side.h"
#include "ui/style/Colour.h"

// libui's types as ImGui's, for its sources and its test support: ImGui stays behind libui.
namespace scoof::ui::details {
    [[nodiscard]]
    inline ImVec2 to_imgui(const Size size) noexcept {
        return {size.width, size.height};
    }

    [[nodiscard]]
    inline ImVec4 to_imgui(const Colour colour) noexcept {
        return {colour.red, colour.green, colour.blue, colour.alpha};
    }

    [[nodiscard]]
    inline ImGuiDir to_imgui(const Side side) noexcept {
        switch (side) {
            case Side::left:   return ImGuiDir_Left;
            case Side::right:  return ImGuiDir_Right;
            case Side::top:    return ImGuiDir_Up;
            case Side::bottom: return ImGuiDir_Down;
        }
        return ImGuiDir_Left;
    }

    // ImGui's keys of letters and of F1 to F12 are each in a row, as libui's are.
    [[nodiscard]]
    inline ImGuiKey to_imgui(const Key key) noexcept {
        const auto at = static_cast<int>(key);
        if (key >= Key::a && key <= Key::z) {
            return static_cast<ImGuiKey>(ImGuiKey_A + (at - static_cast<int>(Key::a)));
        }
        if (key >= Key::f1 && key <= Key::f12) {
            return static_cast<ImGuiKey>(ImGuiKey_F1 + (at - static_cast<int>(Key::f1)));
        }
        switch (key) {
            case Key::home:   return ImGuiKey_Home;
            case Key::end:    return ImGuiKey_End;
            case Key::escape: return ImGuiKey_Escape;
            case Key::enter:  return ImGuiKey_Enter;
            case Key::space:  return ImGuiKey_Space;
            case Key::tab:    return ImGuiKey_Tab;
            default:          return ImGuiKey_None;
        }
    }
}
