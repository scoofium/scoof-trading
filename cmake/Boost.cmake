include(FetchContent)

FetchContent_Declare(
        boostorg
        GIT_REPOSITORY https://github.com/boostorg/boost.git
        GIT_TAG        master
)

FetchContent_MakeAvailable(boostorg)