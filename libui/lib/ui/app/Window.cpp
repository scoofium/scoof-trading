#include "ui/app/Window.h"

#include <atomic>
#include <format>
#include <optional>
#include <string>
#include <utility>

#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>

#include "ui/app/UiContext.h"
#include "ui/details/GlFunctions.h"

namespace scoof::ui {
    namespace {
        // Whether a window is open: ImGui's backends keep theirs in globals, and GLFW is
        // initialised and terminated with it.
        std::atomic<bool> window_open{false};

        // GLFW's description of its last error on this thread, which it gives to a callback
        // rather than return.
        thread_local std::string glfw_error;

        void record_glfw_error(const int code, const char* description) {
            glfw_error = std::format("GLFW error {:#x}: {}", code, description != nullptr ? description : "no description");
        }

        UiError failure(const UiErrc errc, const std::string_view what) {
            return UiError{errc, glfw_error.empty() ? std::string(what) : std::format("{}: {}", what, glfw_error)};
        }
    }

    namespace details {
        // All that an open window holds, undone in the reverse of the order it is made in:
        // GLFW, the window, the UiContext, then ImGui's backends of the two.
        struct WindowState final {
            WindowState() = default;
            WindowState(const WindowState&) = delete;
            WindowState& operator=(const WindowState&) = delete;

            ~WindowState() {
                if (renderer_backend) {
                    ImGui_ImplOpenGL3_Shutdown();
                }
                if (platform_backend) {
                    ImGui_ImplGlfw_Shutdown();
                }
                context.reset();
                if (window != nullptr) {
                    glfwDestroyWindow(window);
                }
                if (glfw) {
                    glfwTerminate();
                }
                window_open.store(false);
            }

            bool glfw = false;
            GLFWwindow* window = nullptr;
            std::optional<GlFunctions> gl;
            std::optional<UiContext> context;
            bool platform_backend = false;
            bool renderer_backend = false;
        };
    }

    std::expected<Window, UiError> Window::open(const WindowOptions& options) {
        if (window_open.exchange(true)) {
            return std::unexpected(UiError{UiErrc::already_open, "a window is open already"});
        }
        // From here on, the state undoes what was done of it, and lets another window open.
        auto state = std::make_unique<details::WindowState>();
        glfw_error.clear();
        static_cast<void>(glfwSetErrorCallback(record_glfw_error)); // the callback before, GLFW's default of none
        if (glfwInit() == GLFW_FALSE) {
            return std::unexpected(failure(UiErrc::platform_failed, "GLFW could not be initialised"));
        }
        state->glfw = true;

        glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
        glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
        glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
#if defined(__APPLE__)
        glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE); // macOS gives a core profile of 3.2 and later only so
#endif
        glfwWindowHint(GLFW_VISIBLE, options.visible ? GLFW_TRUE : GLFW_FALSE);
        // Sized in screen coordinates, as asked, whatever the display's scale.
        glfwWindowHint(GLFW_SCALE_TO_MONITOR, GLFW_FALSE);
        state->window = glfwCreateWindow(options.width, options.height, options.title.c_str(), nullptr, nullptr);
        if (state->window == nullptr) {
            return std::unexpected(failure(UiErrc::window_failed, std::format("no window of {}x{} with an OpenGL 3.3 context", options.width, options.height)));
        }
        glfwMakeContextCurrent(state->window);
        glfwSwapInterval(options.vsync ? 1 : 0);
        state->gl = details::GlFunctions::load();
        if (!state->gl) {
            return std::unexpected(failure(UiErrc::renderer_failed, "OpenGL lacks glViewport, glClearColor or glClear"));
        }

        state->context.emplace(options.context);
        state->context->set_scale(ImGui_ImplGlfw_GetContentScaleForWindow(state->window));
        // Its callbacks installed, chained to any the window had.
        state->platform_backend = ImGui_ImplGlfw_InitForOpenGL(state->window, true);
        if (!state->platform_backend) {
            return std::unexpected(failure(UiErrc::renderer_failed, "ImGui's GLFW backend failed"));
        }
        state->renderer_backend = ImGui_ImplOpenGL3_Init("#version 330 core");
        if (!state->renderer_backend) {
            return std::unexpected(failure(UiErrc::renderer_failed, "ImGui's OpenGL 3 backend failed"));
        }
        return Window(std::move(state));
    }

    Window::Window(std::unique_ptr<details::WindowState> state) noexcept:
        _state(std::move(state)) {}

    Window::Window(Window&&) noexcept = default;
    Window& Window::operator=(Window&&) noexcept = default;
    Window::~Window() = default;

    void Window::run(const std::function<void()>& frame) {
        details::WindowState& state = *_state;
        while (glfwWindowShouldClose(state.window) == GLFW_FALSE) {
            glfwPollEvents();
            // Nothing to see while minimized: wait for it to come back.
            if (glfwGetWindowAttrib(state.window, GLFW_ICONIFIED) != 0) {
                ImGui_ImplGlfw_Sleep(10);
                continue;
            }
            ImGui_ImplOpenGL3_NewFrame();
            ImGui_ImplGlfw_NewFrame();
            ImGui::NewFrame();
            frame();
            ImGui::Render();

            int width = 0;
            int height = 0;
            glfwGetFramebufferSize(state.window, &width, &height);
            const ImVec4 background = ImGui::GetStyle().Colors[ImGuiCol_WindowBg];
            state.gl->viewport(0, 0, width, height);
            state.gl->clear_color(background.x, background.y, background.z, 1.0f);
            state.gl->clear(details::GlFunctions::COLOR_BUFFER_BIT);
            ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
            glfwSwapBuffers(state.window);
        }
    }

    void Window::close() noexcept {
        if (_state) {
            glfwSetWindowShouldClose(_state->window, GLFW_TRUE);
        }
    }

    bool Window::closing() const noexcept {
        return !_state || glfwWindowShouldClose(_state->window) != GLFW_FALSE;
    }
}
