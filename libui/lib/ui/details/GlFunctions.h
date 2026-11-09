#pragma once

#include <optional>

#include <GLFW/glfw3.h>

// OpenGL's functions are of the system's calling convention, which on 32-bit Windows is not C's.
#if defined(_WIN32) && !defined(_WIN64)
#define SCOOF_GL_API __stdcall
#else
#define SCOOF_GL_API
#endif

namespace scoof::ui::details {
    // The few OpenGL functions the window calls itself, to clear each frame before ImGui draws
    // it, looked up through GLFW from the context current: the system's GL headers are not
    // needed for so few, and are not installed everywhere.
    struct GlFunctions final {
        static constexpr unsigned COLOR_BUFFER_BIT = 0x00004000; // GL_COLOR_BUFFER_BIT

        using Viewport = void(SCOOF_GL_API*)(int x, int y, int width, int height);
        using ClearColor = void(SCOOF_GL_API*)(float red, float green, float blue, float alpha);
        using Clear = void(SCOOF_GL_API*)(unsigned mask);

        Viewport viewport;
        ClearColor clear_color;
        Clear clear;

        // Of the context current; nothing if one is missing.
        [[nodiscard]]
        static std::optional<GlFunctions> load() noexcept {
            const GlFunctions gl{
                .viewport = reinterpret_cast<Viewport>(glfwGetProcAddress("glViewport")),
                .clear_color = reinterpret_cast<ClearColor>(glfwGetProcAddress("glClearColor")),
                .clear = reinterpret_cast<Clear>(glfwGetProcAddress("glClear")),
            };
            if (gl.viewport == nullptr || gl.clear_color == nullptr || gl.clear == nullptr) {
                return std::nullopt;
            }
            return gl;
        }
    };
}
