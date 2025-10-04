cmake_minimum_required(VERSION 4.0)
project(boost)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

include(cmake/Boost.cmake)
include(cmake/OpenSSL.cmake)

include_directories(${boostorg_SOURCE_DIR})


add_library(scoof_trading SHARED
        lib/net/Session.h
        lib/net/Session.cpp
)

target_include_directories(scoof_trading PUBLIC lib)
target_link_libraries(scoof_trading PUBLIC boost_beast crypto ssl)


add_executable(example main.cpp)
target_link_libraries(example PUBLIC scoof_trading)

enable_testing()
add_subdirectory(tests)