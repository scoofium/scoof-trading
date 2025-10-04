include(FetchContent)

FetchContent_Declare(
        ta-lib
        GIT_REPOSITORY https://github.com/TA-Lib/ta-lib.git
        GIT_TAG        v0.6.4
        GIT_SHALLOW    TRUE
)

FetchContent_MakeAvailable(ta-lib)