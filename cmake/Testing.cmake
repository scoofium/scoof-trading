include(FetchContent)
include(GoogleTest)

set(SAVED_CMAKE_CXX_STANDARD ${CMAKE_CXX_STANDARD})
set(CMAKE_CXX_STANDARD 17)

FetchContent_Declare(
        googletest
        URL https://github.com/google/googletest/releases/download/v1.17.0/googletest-1.17.0.tar.gz
        URL_HASH SHA256=65fab701d9829d38cb77c14acdc431d2108bfdbf8979e40eb8ae567edf10b27c
        SYSTEM
        EXCLUDE_FROM_ALL
)

set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googletest)

set(CMAKE_CXX_STANDARD ${SAVED_CMAKE_CXX_STANDARD})

# Adds a GoogleTest executable of `path`, linked to the LIBS given, whose tests CTest runs,
# listed by running it once it is built. LABEL and TIMEOUT, in seconds, apply to each of its
# tests: label those that need the internet "network", which `ctest -LE network` skips. Its
# directory is on its include path, for the helpers the tests of a library share.
#
# Listing after the build keeps each run of CTest cheap: listed when CTest runs instead
# (CMAKE_GTEST_DISCOVER_TESTS_DISCOVERY_MODE=PRE_TEST), every run of it lists every executable
# again, and starts each test through a CMake script, some 2 seconds a run here, which an IDE
# that runs its tests one CTest run each pays for every test.
#
#   add_test_executable(target path LIBS lib... [LABEL label] [TIMEOUT seconds])
function(add_test_executable target path)
    cmake_parse_arguments(PARSE_ARGV 2 TEST "" "LABEL;TIMEOUT" "LIBS")
    if (TEST_UNPARSED_ARGUMENTS)
        message(FATAL_ERROR "add_test_executable(${target}): unknown arguments ${TEST_UNPARSED_ARGUMENTS}")
    endif ()

    add_executable(${target} ${path})
    strict_build_mode(${target})
    # Of every test, for the coverage report (cmake/Coverage.cmake), which reads each binary
    # the tests ran.
    set_property(GLOBAL APPEND PROPERTY SCOOF_TEST_EXECUTABLES ${target})

    target_link_libraries(${target} PRIVATE ${TEST_LIBS} GTest::gtest GTest::gtest_main)
    target_include_directories(${target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

    set(discovery "")
    if (TEST_LABEL OR TEST_TIMEOUT)
        list(APPEND discovery PROPERTIES)
    endif ()
    if (TEST_LABEL)
        list(APPEND discovery LABELS ${TEST_LABEL})
    endif ()
    if (TEST_TIMEOUT)
        list(APPEND discovery TIMEOUT ${TEST_TIMEOUT})
    endif ()
    gtest_discover_tests(${target} ${discovery})
endfunction()
