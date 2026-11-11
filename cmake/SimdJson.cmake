include(FetchContent)

set(SIMDJSON_DEVELOPER_MODE OFF CACHE INTERNAL "")

FetchContent_Declare(
        simdjson
        URL https://github.com/simdjson/simdjson/archive/refs/tags/v5.1.1.tar.gz
        URL_HASH SHA256=d669fa399613c20bbf7705f057a72984331b223cd5e8d20666ef063dbf97f3e6
        SYSTEM
        EXCLUDE_FROM_ALL
)

FetchContent_MakeAvailable(simdjson)
