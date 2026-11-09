include(FetchContent)

# GLFW makes the viewer's window and its OpenGL context. It loads OpenGL itself at run time, so
# no GL headers or libraries are needed to build it; X11's headers are, on Linux.
set(GLFW_BUILD_EXAMPLES OFF CACHE INTERNAL "")
set(GLFW_BUILD_TESTS OFF CACHE INTERNAL "")
set(GLFW_BUILD_DOCS OFF CACHE INTERNAL "")
set(GLFW_INSTALL OFF CACHE INTERNAL "")

# On Linux, Wayland is built for when its headers and wayland-scanner are installed
# (libwayland-dev, libxkbcommon-dev), and left out otherwise: GLFW then opens its windows
# through X11, which a Wayland desktop runs too, through XWayland. Looked for on each
# configuration, so that installing them is enough to have it.
if (UNIX AND NOT APPLE)
    find_package(PkgConfig QUIET)
    find_program(SCOOF_WAYLAND_SCANNER wayland-scanner)
    if (PkgConfig_FOUND)
        pkg_check_modules(SCOOF_WAYLAND QUIET wayland-client wayland-cursor wayland-egl xkbcommon)
    endif ()
    if (SCOOF_WAYLAND_FOUND AND SCOOF_WAYLAND_SCANNER)
        set(GLFW_BUILD_WAYLAND ON CACHE INTERNAL "")
    else ()
        set(GLFW_BUILD_WAYLAND OFF CACHE INTERNAL "")
        message(STATUS "GLFW without Wayland, whose headers or wayland-scanner are not installed: its windows open through X11")
    endif ()
endif ()

FetchContent_Declare(
        glfw
        URL https://github.com/glfw/glfw/releases/download/3.5.1/glfw-3.5.1.zip
        URL_HASH SHA256=ea79bc5feffc254c87291980c2d0bce9acebb68c4983b79f961dcd2cb8a611a0
        SYSTEM
        EXCLUDE_FROM_ALL
)

FetchContent_MakeAvailable(glfw)
