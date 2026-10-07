include(FetchContent)

set(SIMDJSON_DEVELOPER_MODE OFF CACHE INTERNAL "")

FetchContent_Declare(
        simdjson
        URL https://github.com/simdjson/simdjson/archive/refs/tags/v5.0.1.tar.gz
        URL_HASH SHA256=8f7fcd06418b461d8b4d610004cb5e16b0887f7eef905021fda51a9c28277769
        SYSTEM
        EXCLUDE_FROM_ALL
)

FetchContent_MakeAvailable(simdjson)
