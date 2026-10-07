include(FetchContent)

set(SAVED_CMAKE_CXX_STANDARD ${CMAKE_CXX_STANDARD})
set(CMAKE_CXX_STANDARD 17)

FetchContent_Declare(
        googlebench
        URL https://github.com/google/benchmark/archive/refs/tags/v1.9.5.zip
        URL_HASH SHA256=68c9c65cee4864db42c3af9ff5b5cfa32ce1b01d9653136c5f4ff96e18a9b8f2
        SYSTEM
        EXCLUDE_FROM_ALL
)

# Only the library: its own tests would need a second GoogleTest, and its -Werror trips on newer compilers.
set(BENCHMARK_ENABLE_TESTING OFF CACHE BOOL "" FORCE)
set(BENCHMARK_ENABLE_GTEST_TESTS OFF CACHE BOOL "" FORCE)
set(BENCHMARK_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
set(BENCHMARK_INSTALL_DOCS OFF CACHE BOOL "" FORCE)
set(BENCHMARK_ENABLE_WERROR OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googlebench)

set(CMAKE_CXX_STANDARD ${SAVED_CMAKE_CXX_STANDARD})

# Adds a benchmark executable, and a CTest smoke run of it (one iteration of each benchmark,
# label "bench") so the benchmarks keep compiling and running. Measure with the executable itself.
function(add_bench_executable target path)
    add_executable(${target} ${path})
    strict_build_mode(${target})

    target_compile_features(${target} PRIVATE cxx_std_23)
    target_link_libraries(${target} PRIVATE benchmark::benchmark benchmark::benchmark_main ${ARGN})

    add_test(NAME ${target} COMMAND ${target} --benchmark_min_time=1x)
    set_tests_properties(${target} PROPERTIES LABELS bench)
endfunction()
