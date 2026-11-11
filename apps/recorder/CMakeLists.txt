# The market data recorder: a venue's public market data, live, written to Parquet files that
# libstore reads back for backtests. The library is what records, knowing no venue: a
# MarketRecorder over libstore's AsyncRecorder, and the recording, which runs any venue's
# MarketFeed into it. The program is all that knows the venues.
file(GLOB RECORDER_HEADERS CONFIGURE_DEPENDS lib/recorder/*.h)

add_library(recorder STATIC
        lib/recorder/InstrumentPages.cpp
        lib/recorder/MarketRecorder.cpp
        lib/recorder/RecorderOptions.cpp
)
target_sources(recorder PUBLIC
        FILE_SET HEADERS
        BASE_DIRS lib
        FILES ${RECORDER_HEADERS}
)
target_compile_features(recorder PUBLIC cxx_std_23)
target_include_directories(recorder PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/lib)
# cli for the command line and the log, adapter_common for what a feed hands on, and libio for
# the loop the recording runs.
target_link_libraries(recorder PUBLIC cli store adapter_common io)

strict_build_mode(recorder)

# How a recording is going, written to Redis for a dashboard: a heartbeat, the freshness of each
# instrument's data, and the counters. A target of its own, so that the recorder alone does not
# build Boost.Redis; protocol_redis writes the entries.
file(GLOB RECORDER_REDIS_HEADERS CONFIGURE_DEPENDS lib/recorder/redis/*.h)

add_library(recorder_redis STATIC
        lib/recorder/redis/RecorderPublisher.cpp
)
target_sources(recorder_redis PUBLIC
        FILE_SET HEADERS
        BASE_DIRS lib
        FILES ${RECORDER_REDIS_HEADERS}
)
target_link_libraries(recorder_redis PUBLIC recorder connect_redis PRIVATE protocol_redis)

strict_build_mode(recorder_redis)

# The program, as the examples are: not in builds without them. It links every venue's adapter.
if (SCOOF_BUILD_EXAMPLES)
    add_executable(scoof_recorder app/main.cpp)
    strict_build_mode(scoof_recorder)
    target_link_libraries(scoof_recorder PRIVATE recorder recorder_redis adapter_bybit adapter_okx)
endif ()

if (BUILD_TESTING)
    add_subdirectory(tests)
endif ()
