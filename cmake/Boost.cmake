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
