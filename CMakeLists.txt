cmake_minimum_required(VERSION 3.28)
project(scoofium VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)

# Permanently enable compile commands for cmake debugging purposes
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

list(APPEND CMAKE_MODULE_PATH ${PROJECT_SOURCE_DIR}/cmake)

option(SCOOF_BUILD_BENCHMARKS "Build the benchmarks, with a smoke run of each among the tests" ON)
option(SCOOF_BUILD_EXAMPLES "Build the example programs" ON)
option(SCOOF_BUILD_STORE "Build libstore, the Parquet reader, and Apache Arrow for it, which adds minutes to a clean build" ON)

# Turns testing on (BUILD_TESTING, ON by default); each library adds its tests only with it.
include(CTest)

include(BuildType)
include(Lto)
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
if (SCOOF_BUILD_STORE)
    include(Arrow)
endif ()

add_subdirectory(libtools)
add_subdirectory(libmodel)
add_subdirectory(libengine)
add_subdirectory(libio)
add_subdirectory(libconnect)
add_subdirectory(libprotocol)
add_subdirectory(libadapter)
add_subdirectory(liboutput)
add_subdirectory(libsim)
if (SCOOF_BUILD_STORE)
    add_subdirectory(libstore)
endif ()
