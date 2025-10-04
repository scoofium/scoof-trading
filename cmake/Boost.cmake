include(FetchContent)

FetchContent_Declare(
        boostorg
        GIT_REPOSITORY https://github.com/boostorg/boost.git
        GIT_TAG        boost-1.89.0
)

FetchContent_MakeAvailable(boostorg)