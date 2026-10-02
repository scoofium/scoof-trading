include(FetchContent)

set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELEASE ON)

FetchContent_Declare(
        boringssl
        URL https://github.com/google/boringssl/releases/download/0.20260813.0/boringssl-0.20260813.0.tar.gz
        URL_HASH SHA256=37e23cb9a5fa54f01b07cadd653cebc1d1b235945439a6c334fea58ea47b5b0a
        SYSTEM
        EXCLUDE_FROM_ALL
)

# With BUILD_TESTING on (include(CTest) turns it on), BoringSSL adds its bundled GoogleTest and
# Google Benchmark, whose "benchmark" targets clash with ours from cmake/GoogleBench.cmake.
# Its tests are never built here, so configure it without them.
set(SAVED_BUILD_TESTING ${BUILD_TESTING})
set(BUILD_TESTING OFF)
FetchContent_MakeAvailable(boringssl)
set(BUILD_TESTING ${SAVED_BUILD_TESTING})