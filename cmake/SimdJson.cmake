include(FetchContent)

set(SIMDJSON_DEVELOPER_MODE OFF CACHE INTERNAL "")

FetchContent_Declare(
        simdjson
        URL https://github.com/simdjson/simdjson/archive/refs/tags/v5.0.1.tar.gz
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
        SYSTEM
        EXCLUDE_FROM_ALL
)

FetchContent_MakeAvailable(simdjson)
