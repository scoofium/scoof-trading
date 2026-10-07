cmake_minimum_required(VERSION 3.28)
project(scoofium VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)

# Permanently enable compile commands for cmake debugging purposes
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

list(APPEND CMAKE_MODULE_PATH ${CMAKE_SOURCE_DIR})

# Turns testing on (BUILD_TESTING, ON by default); each library adds its tests only with it.
include(CTest)

include(cmake/BuildType)
include(cmake/Lto)
if (BUILD_TESTING)
    include(cmake/GoogleTest)
endif ()
include(cmake/GoogleBench)

add_subdirectory(libtools)
add_subdirectory(libmodel)
add_subdirectory(libengine)
add_subdirectory(libio)
add_subdirectory(libconnect)
add_subdirectory(libprotocol)
add_subdirectory(libadapter)
add_subdirectory(liboutput)
add_subdirectory(libsim)
