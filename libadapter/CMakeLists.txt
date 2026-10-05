# Exchange adapters: each connects the engine to one venue, turning its streams and REST API
# (libconnect, libprotocol) into the engine's data and commands (libengine, libmodel).
#
# One target per venue, so that an application links only the venues it trades, and one for
# what they share. details/ directories hold what a target's own sources share, so they are not
# among the headers it exports.

# What every venue's adapter shares: reconnecting, keeping a connection's subscriptions, books.
file(GLOB_RECURSE COMMON_HEADERS CONFIGURE_DEPENDS lib/common/*.h)
list(FILTER COMMON_HEADERS EXCLUDE REGEX "/details/")

add_library(adapter_common STATIC
        lib/common/Backoff.cpp
        lib/common/RestFetch.cpp
        lib/common/StreamConnection.cpp
)
target_sources(adapter_common PUBLIC
        FILE_SET HEADERS
        BASE_DIRS lib
        FILES ${COMMON_HEADERS}
)
target_compile_features(adapter_common PUBLIC cxx_std_23)
target_include_directories(adapter_common PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/lib)
target_link_libraries(adapter_common PUBLIC connect engine model)

strict_build_mode(adapter_common)

# Bybit's V5 API.
file(GLOB_RECURSE BYBIT_HEADERS CONFIGURE_DEPENDS lib/bybit/*.h)
list(FILTER BYBIT_HEADERS EXCLUDE REGEX "/details/")

add_library(adapter_bybit STATIC
        lib/bybit/ExecutionTracker.cpp
        lib/bybit/InstrumentLoader.cpp
        lib/bybit/MarketFeed.cpp
        lib/bybit/Streams.cpp
        lib/bybit/Symbology.cpp
        lib/bybit/details/ExecutionConverter.cpp
        lib/bybit/details/HistoryLoader.cpp
        lib/bybit/details/InstrumentConverter.cpp
        lib/bybit/details/MarketConverter.cpp
)
target_sources(adapter_bybit PUBLIC
        FILE_SET HEADERS
        BASE_DIRS lib
        FILES ${BYBIT_HEADERS}
)
target_compile_features(adapter_bybit PUBLIC cxx_std_23)
target_link_libraries(adapter_bybit PUBLIC adapter_common protocol)

strict_build_mode(adapter_bybit)

# OKX's V5 API.
file(GLOB_RECURSE OKX_HEADERS CONFIGURE_DEPENDS lib/okx/*.h)
list(FILTER OKX_HEADERS EXCLUDE REGEX "/details/")

add_library(adapter_okx STATIC
        lib/okx/ExecutionTracker.cpp
        lib/okx/InstrumentLoader.cpp
        lib/okx/MarketFeed.cpp
        lib/okx/Streams.cpp
        lib/okx/Symbology.cpp
        lib/okx/details/ExecutionConverter.cpp
        lib/okx/details/HistoryLoader.cpp
        lib/okx/details/InstrumentConverter.cpp
        lib/okx/details/MarketConverter.cpp
)
target_sources(adapter_okx PUBLIC
        FILE_SET HEADERS
        BASE_DIRS lib
        FILES ${OKX_HEADERS}
)
target_compile_features(adapter_okx PUBLIC cxx_std_23)
target_link_libraries(adapter_okx PUBLIC adapter_common protocol)

strict_build_mode(adapter_okx)

add_executable(bybit_instruments examples/bybit_instruments.cpp)
strict_build_mode(bybit_instruments)
target_link_libraries(bybit_instruments PRIVATE adapter_bybit)

add_executable(bybit_stream examples/bybit_stream.cpp)
strict_build_mode(bybit_stream)
target_link_libraries(bybit_stream PRIVATE adapter_bybit)

add_executable(okx_instruments examples/okx_instruments.cpp)
strict_build_mode(okx_instruments)
target_link_libraries(okx_instruments PRIVATE adapter_okx)

add_executable(okx_stream examples/okx_stream.cpp)
strict_build_mode(okx_stream)
target_link_libraries(okx_stream PRIVATE adapter_okx)

add_executable(okx_feed examples/okx_feed.cpp)
strict_build_mode(okx_feed)
target_link_libraries(okx_feed PRIVATE adapter_okx)

add_subdirectory(tests)
