include(FetchContent)

set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -fPIC")
set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELEASE ON)

FetchContent_Declare(
        ta-lib
        URL https://github.com/TA-Lib/ta-lib/archive/refs/tags/v0.6.4.zip
)

FetchContent_MakeAvailable(ta-lib)