cmake_minimum_required(VERSION 3.28)
project(scoofium VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)

# Permanently enable compile commands for cmake debugging purposes
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# clangd looks for the compile commands in build/, not in a preset's own tree under it, so the
# tree configured last is linked there. Only when this is the top project and the tree is one of
# those, so a build elsewhere leaves the link alone. Where links aren't allowed (Windows without
# developer mode) the file is copied instead, which fails the first time, before it is generated:
# the result is taken so that this doesn't stop the configuration.
cmake_path(GET PROJECT_BINARY_DIR PARENT_PATH SCOOF_BUILD_ROOT)
if (PROJECT_IS_TOP_LEVEL AND SCOOF_BUILD_ROOT STREQUAL "${PROJECT_SOURCE_DIR}/build")
    file(CREATE_LINK ${PROJECT_BINARY_DIR}/compile_commands.json
         ${SCOOF_BUILD_ROOT}/compile_commands.json
         RESULT SCOOF_COMPILE_COMMANDS_LINK COPY_ON_ERROR SYMBOLIC)
endif ()

list(APPEND CMAKE_MODULE_PATH ${PROJECT_SOURCE_DIR}/cmake)

option(SCOOF_BUILD_BENCHMARKS "Build the benchmarks, with a smoke run of each among the tests" ON)
option(SCOOF_BUILD_EXAMPLES "Build the example programs" ON)
# The viewer and libui, its primitives over Dear ImGui and ImPlot, in a GLFW window: OFF for a
# build where there is no use for them, which then needs neither these nor X11's headers.
option(SCOOF_BUILD_UI "Build libui and the viewer" ON)

# Turns testing on (BUILD_TESTING, ON by default); each library adds its tests only with it.
include(CTest)

include(BuildType)
include(Lto)
include(VenueLibrary)
if (BUILD_TESTING)
    include(Testing)
endif ()
if (SCOOF_BUILD_BENCHMARKS)
    include(Benchmarks)
endif ()
# The libraries' own dependencies, each made available once, for all of them.
include(Boost)
include(BoringSSL)
include(SimdJson)
include(Arrow)
if (SCOOF_BUILD_UI)
    include(Glfw)
    include(ImGui)
    include(ImPlot)
endif ()

add_subdirectory(libtools)
add_subdirectory(libmodel)
add_subdirectory(libengine)
add_subdirectory(libio)
add_subdirectory(libconnect)
add_subdirectory(libprotocol)
add_subdirectory(libadapter)
add_subdirectory(liblive)
add_subdirectory(liboutput)
add_subdirectory(libsim)
add_subdirectory(libstore)
if (SCOOF_BUILD_UI)
    add_subdirectory(libui)
endif ()
add_subdirectory(librobot)
add_subdirectory(scoof)
add_subdirectory(apps/common)
add_subdirectory(apps/collector)
add_subdirectory(apps/downloader)
add_subdirectory(apps/inspector)
add_subdirectory(apps/csv)
if (SCOOF_BUILD_UI)
    add_subdirectory(apps/visualizer)
endif ()

# The coverage report reads every test's binary, so comes once they are all added.
if (CMAKE_BUILD_TYPE STREQUAL "Coverage")
    include(Coverage)
endif ()
