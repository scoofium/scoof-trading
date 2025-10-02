cmake_minimum_required(VERSION 4.0)
project(boost)

set(CMAKE_CXX_STANDARD 20)

include(cmake/Boost.cmake)
include(cmake/OpenSSL.cmake)

include_directories(${boostorg_SOURCE_DIR})

add_executable(scoof_trading main.cpp)
target_link_libraries(scoof_trading PUBLIC boost_beast crypto ssl)
