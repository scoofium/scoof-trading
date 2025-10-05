cmake_minimum_required(VERSION 3.28)
project(boost)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

include(cmake/Boost.cmake)
include(cmake/OpenSSL.cmake)
include(cmake/BuildType.cmake)
include(cmake/TA-Lib.cmake)

set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELEASE ON)
set(CMAKE_CXX_FLAGS_RELEASE "${CMAKE_CXX_FLAGS_RELEASE} -Wall -Wextra -Wpedantic -Werror -Wno-unused-parameter -Wno-unused-variable")
set(CMAKE_CXX_FLAGS_DEBUG "${CMAKE_CXX_FLAGS_DEBUG}")

add_library(scoof_trading SHARED
        lib/net/HttpSession.h
        lib/net/HttpSession.cpp
        lib/okx/OkxConnector.cpp
        lib/okx/OkxConnector.h
        lib/okx/OkxMessages.h
        lib/okx/OkxMessages.cpp
        lib/Crypto.h
)

target_include_directories(scoof_trading PUBLIC lib)
target_link_libraries(scoof_trading PUBLIC Boost::json Boost::beast OpenSSL::Crypto OpenSSL::SSL)

add_executable(example main.cpp
        bin/cli/Config.cpp
        bin/cli/Config.h
)

target_compile_options(boost_json PUBLIC "-fPIC")
target_link_libraries(example PUBLIC scoof_trading Boost::json Boost::program_options ta-lib-static)

enable_testing()
add_subdirectory(tests)