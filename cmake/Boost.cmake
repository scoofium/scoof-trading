include(FetchContent)

if (CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    # GCC's -Wmaybe-uninitialized reports what is not, in optimized builds, of Asio and Beast's
    # code inlined into ours above all.
    set(CMAKE_CXX_FLAGS_RELEASE "${CMAKE_CXX_FLAGS_RELEASE} -Wno-maybe-uninitialized")
endif ()

# Only the libraries used here, and those they need; else Boost configures all of its 150 or so.
set(BOOST_INCLUDE_LIBRARIES asio beast redis CACHE STRING "" FORCE)

FetchContent_Declare(
        boostorg
        URL https://github.com/boostorg/boost/releases/download/boost-1.92.0/boost-1.92.0-cmake.zip
        URL_HASH SHA256=f47ee00d5870f006ef95a7be307be6553a769428d48ee98f20e856b9c3dfd3a2
        SYSTEM
        EXCLUDE_FROM_ALL
)

FetchContent_MakeAvailable(boostorg)

# Without its deprecated interface, Asio's calls of an error_code& return nothing, rather than the
# same error_code again, which no one reads and clang-tidy's bugprone-unused-return-value reports.
# Set on the target that the rest of Asio, Beast and Redis link, so that every file including Asio
# sees the same declarations.
target_compile_definitions(boost_asio_core INTERFACE BOOST_ASIO_NO_DEPRECATED)
