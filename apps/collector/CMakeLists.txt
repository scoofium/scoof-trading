# The market data collector: a venue's public market data, live, written to Parquet files that
# libstore reads back for backtests. The library is what records, knowing no venue: a
# MarketCollector over libstore's AsyncRecorder, and the recording, which runs any venue's
# MarketFeed into it. The program is all that knows the venues.
file(GLOB COLLECTOR_HEADERS CONFIGURE_DEPENDS lib/collector/*.h)

add_library(collector STATIC
        lib/collector/InstrumentPages.cpp
        lib/collector/MarketCollector.cpp
        lib/collector/CollectorOptions.cpp
)
target_sources(collector PUBLIC
        FILE_SET HEADERS
        BASE_DIRS lib
        FILES ${COLLECTOR_HEADERS}
)
target_compile_features(collector PUBLIC cxx_std_23)
target_include_directories(collector PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/lib)
# cli for the command line, liboutput for the log, and adapter_common for what a feed hands on
# and, through libconnect, the loop the recording runs on.
target_link_libraries(collector PUBLIC cli output store adapter_common)

strict_build_mode(collector)

# How a recording is going, written to Redis for a dashboard: a heartbeat, the freshness of each
# instrument's data, and the counters. A target of its own, so that the collector alone does not
# build Boost.Redis; each record writes its own fields.
file(GLOB COLLECTOR_REDIS_HEADERS CONFIGURE_DEPENDS lib/collector/redis/*.h)

add_library(collector_redis STATIC
        lib/collector/redis/CollectorPublisher.cpp
)
target_sources(collector_redis PUBLIC
        FILE_SET HEADERS
        BASE_DIRS lib
        FILES ${COLLECTOR_REDIS_HEADERS}
)
target_link_libraries(collector_redis PUBLIC collector connect_redis)

strict_build_mode(collector_redis)

# The recording written to a time-series database too, as it comes, through libtsdb's sink: a target
# of its own, so that the collector alone links nothing of it.
file(GLOB COLLECTOR_TSDB_HEADERS CONFIGURE_DEPENDS lib/collector/tsdb/*.h)

add_library(collector_tsdb STATIC
        lib/collector/tsdb/TsdbTap.cpp
)
target_sources(collector_tsdb PUBLIC
        FILE_SET HEADERS
        BASE_DIRS lib
        FILES ${COLLECTOR_TSDB_HEADERS}
)
target_link_libraries(collector_tsdb PUBLIC collector tsdb)

strict_build_mode(collector_tsdb)

# The program, as the examples are: not in builds without them. It links every venue's adapter.
if (SCOOF_BUILD_EXAMPLES)
    add_executable(scoof_collector app/main.cpp)
    strict_build_mode(scoof_collector)
    target_link_libraries(scoof_collector PRIVATE collector collector_redis collector_tsdb tsdb_questdb adapter_binance adapter_bybit adapter_okx)
endif ()

if (BUILD_TESTING)
    add_subdirectory(tests)
endif ()
