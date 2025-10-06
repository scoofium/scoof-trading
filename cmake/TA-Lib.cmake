include(FetchContent)

set(CMAKE_CXX_FLAGS_RELEASE "${CMAKE_CXX_FLAGS_RELEASE} -flto=auto")
FetchContent_Declare(
        ta-lib
        GIT_REPOSITORY https://github.com/TA-Lib/ta-lib.git
        GIT_TAG        v0.6.4
        GIT_SHALLOW    TRUE
        EXCLUDE_FROM_ALL
)

FetchContent_MakeAvailable(ta-lib)