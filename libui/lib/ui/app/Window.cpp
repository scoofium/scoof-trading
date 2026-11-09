#include "ui/app/Window.h"

#include <atomic>
#include <cassert>
#include <chrono>
#include <format>
#include <mutex>
#include <optional>
#include <string>
#include <utility>

#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>

#include "ui/app/FramePacer.h"
#include "ui/app/UiContext.h"
#include "ui/app/Wake.h"
#include "ui/details/FrameRequests.h"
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

        // Whether the window's input or its size changed since the loop last looked, which its
        // callbacks say: set on the thread that draws, by glfwPollEvents() and its kin.
        std::atomic<bool> window_changed{false};

        // Whether wake() may post GLFW an event: from once the window is open until it begins
        // to close, as glfwPostEmptyEvent() is safe from any thread only while GLFW is
        // initialised. Under wake_mutex, which a wake holds while it posts, so that the window
        // closing waits for it before it terminates GLFW, and those after it post nothing.
        std::mutex wake_mutex;
        bool can_wake = false;

        void mark_changed() noexcept {
            window_changed.store(true, std::memory_order_relaxed);
        }

        // Callbacks of every input and of the window's size and state, set before ImGui's
        // backend installs its own, which call those they replace, so that ImGui is given
        // every event as before, and the loop knows of each.
        void watch_for_changes(GLFWwindow* window) {
            static_cast<void>(glfwSetWindowFocusCallback(window, [](GLFWwindow*, int) { mark_changed(); }));
            static_cast<void>(glfwSetCursorEnterCallback(window, [](GLFWwindow*, int) { mark_changed(); }));
            static_cast<void>(glfwSetCursorPosCallback(window, [](GLFWwindow*, double, double) { mark_changed(); }));
            static_cast<void>(glfwSetMouseButtonCallback(window, [](GLFWwindow*, int, int, int) { mark_changed(); }));
            static_cast<void>(glfwSetScrollCallback(window, [](GLFWwindow*, double, double) { mark_changed(); }));
            static_cast<void>(glfwSetKeyCallback(window, [](GLFWwindow*, int, int, int, int) { mark_changed(); }));
            static_cast<void>(glfwSetCharCallback(window, [](GLFWwindow*, unsigned) { mark_changed(); }));
            // ImGui's backend has none of these: they are this window's alone.
            static_cast<void>(glfwSetFramebufferSizeCallback(window, [](GLFWwindow*, int, int) { mark_changed(); }));
            static_cast<void>(glfwSetWindowRefreshCallback(window, [](GLFWwindow*) { mark_changed(); }));
            static_cast<void>(glfwSetWindowIconifyCallback(window, [](GLFWwindow*, int) { mark_changed(); }));
            static_cast<void>(glfwSetWindowContentScaleCallback(window, [](GLFWwindow*, float, float) { mark_changed(); }));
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
                {
                    const std::scoped_lock lock(wake_mutex);
                    can_wake = false;
                }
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
            bool wait_for_events = true;
            double idle_frame_after = 1.0; // seconds, as GLFW takes them
            float scale = 1.0f;            // the display's content scale the style is of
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
        state->scale = ImGui_ImplGlfw_GetContentScaleForWindow(state->window);
        state->context->set_scale(state->scale);
        state->wait_for_events = options.wait_for_events;
        state->idle_frame_after = std::chrono::duration<double>(options.idle_frame_after).count();
        watch_for_changes(state->window);
        // Its callbacks installed, chained to those the window had: watch_for_changes()'s.
        state->platform_backend = ImGui_ImplGlfw_InitForOpenGL(state->window, true);
        if (!state->platform_backend) {
            return std::unexpected(failure(UiErrc::renderer_failed, "ImGui's GLFW backend failed"));
        }
        state->renderer_backend = ImGui_ImplOpenGL3_Init("#version 330 core");
        if (!state->renderer_backend) {
            return std::unexpected(failure(UiErrc::renderer_failed, "ImGui's OpenGL 3 backend failed"));
        }
        // What a window before left is not this one's to act on.
        window_changed.store(false, std::memory_order_relaxed);
        static_cast<void>(details::take_frame_request()); // forgotten, asked for or not
        {
            const std::scoped_lock lock(wake_mutex);
            can_wake = true;
        }
        return Window(std::move(state));
    }

    void wake() noexcept {
        const std::scoped_lock lock(wake_mutex);
        if (!can_wake) {
            return;
        }
        // A change, as input is, so that its frames settle it; then the wait it ends.
        mark_changed();
        glfwPostEmptyEvent();
    }

    Window::Window(std::unique_ptr<details::WindowState> state) noexcept:
        _state(std::move(state)) {}

    Window::Window(Window&&) noexcept = default;
    Window& Window::operator=(Window&&) noexcept = default;
    Window::~Window() = default;

    void Window::run(const std::function<void()>& frame) {
        assert(_state && "run() of a window moved from");
        details::WindowState& state = *_state;
        FramePacer pacer;
        while (glfwWindowShouldClose(state.window) == GLFW_FALSE) {
            if (state.wait_for_events && pacer.idle()) {
                glfwWaitEventsTimeout(state.idle_frame_after);
            } else {
                glfwPollEvents();
            }
            if (glfwWindowShouldClose(state.window) != GLFW_FALSE) {
                break; // closed while it waited: no frame of a window going
            }
            if (window_changed.exchange(false, std::memory_order_relaxed)) {
                pacer.changed();
            } else if (pacer.idle()) {
                pacer.timed_out();
            }
            // Nothing to see while minimized: wait for it to come back, which is a change.
            if (glfwGetWindowAttrib(state.window, GLFW_ICONIFIED) != 0) {
                glfwWaitEvents();
                continue;
            }
            // Moved to a display of another scale, as from a laptop's to a monitor, the style
            // and the fonts are of the new one, as they were of the first.
            if (const float scale = ImGui_ImplGlfw_GetContentScaleForWindow(state.window); scale != state.scale) {
                state.scale = scale;
                state.context->set_scale(scale);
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
            // Text being typed has a caret that blinks.
            pacer.drawn(details::take_frame_request() || ImGui::GetIO().WantTextInput);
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
