include(FetchContent)

# Dear ImGui, of its docking branch, so that the viewer's panels can be docked and torn off.
# It has no CMake build of its own, so its targets are made here, built only by what links them:
#
#   imgui::imgui         the core: windows, widgets, and the draw lists a backend renders
#   imgui::glfw_opengl3  the backends of a GLFW window and an OpenGL 3 renderer, which loads
#                        OpenGL at run time (dlopen, or opengl32.dll), so that no GL headers or
#                        libraries are needed to build it
#   imgui::null          the null backends, for tests: frames made with no window and drawn by
#                        no renderer, so that they run where there is no display, as in CI
#
# Its obsolete functions are left out, so that what is written against it is of the API it has.
FetchContent_Declare(
        imgui
        URL https://github.com/ocornut/imgui/archive/refs/tags/v1.93.0-docking.tar.gz
        URL_HASH SHA256=746c265540bd3aa109570f29492ef4d8f5b421dd9fd0049c35ca35f21496f1a5
        SYSTEM
        EXCLUDE_FROM_ALL
)

FetchContent_MakeAvailable(imgui)

add_library(imgui STATIC EXCLUDE_FROM_ALL
        ${imgui_SOURCE_DIR}/imgui.cpp
        ${imgui_SOURCE_DIR}/imgui_draw.cpp
        ${imgui_SOURCE_DIR}/imgui_tables.cpp
        ${imgui_SOURCE_DIR}/imgui_widgets.cpp
)
target_include_directories(imgui SYSTEM PUBLIC ${imgui_SOURCE_DIR})
target_compile_definitions(imgui PUBLIC IMGUI_DISABLE_OBSOLETE_FUNCTIONS)
add_library(imgui::imgui ALIAS imgui)

add_library(imgui_glfw_opengl3 STATIC EXCLUDE_FROM_ALL
        ${imgui_SOURCE_DIR}/backends/imgui_impl_glfw.cpp
        ${imgui_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp
)
target_include_directories(imgui_glfw_opengl3 SYSTEM PUBLIC ${imgui_SOURCE_DIR}/backends)
target_link_libraries(imgui_glfw_opengl3 PUBLIC imgui glfw PRIVATE ${CMAKE_DL_LIBS})
# GLFW's header includes the system's GL header unless told not to, which the OpenGL backend
# has no use for, with a loader of its own, and which is not installed without libgl-dev.
target_compile_definitions(imgui_glfw_opengl3 PUBLIC GLFW_INCLUDE_NONE)
add_library(imgui::glfw_opengl3 ALIAS imgui_glfw_opengl3)

add_library(imgui_null STATIC EXCLUDE_FROM_ALL
        ${imgui_SOURCE_DIR}/backends/imgui_impl_null.cpp
)
target_include_directories(imgui_null SYSTEM PUBLIC ${imgui_SOURCE_DIR}/backends)
target_link_libraries(imgui_null PUBLIC imgui)
add_library(imgui::null ALIAS imgui_null)
