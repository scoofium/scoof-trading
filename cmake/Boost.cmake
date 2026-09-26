include(FetchContent)

set(CMAKE_CXX_FLAGS_RELEASE "${CMAKE_CXX_FLAGS_RELEASE} -Wno-maybe-uninitialized")
set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELEASE ON)

FetchContent_Declare(
        boostorg
        URL https://github.com/boostorg/boost/releases/download/boost-1.92.0/boost-1.92.0-cmake.zip
        URL_HASH SHA256=f47ee00d5870f006ef95a7be307be6553a769428d48ee98f20e856b9c3dfd3a2
)

FetchContent_MakeAvailable(boostorg)