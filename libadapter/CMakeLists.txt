# Exchange adapters: each connects the engine to one venue, turning its streams and REST API
# (libconnect, libprotocol) into the engine's data and commands (libengine, libmodel).
#
# One target per venue, so that an application links only the venues it trades, and one for
# what they share. A venue's details/ directory holds what its own sources share, so it is not
# among the headers it exports; common/details/ holds the parts every venue's adapter is built
# of, which the venues' headers use, so it is.

# What every venue's adapter shares: reconnecting streams and keeping their subscriptions,
# loading instrument lists, fetching history, tracking orders, what the private feeds hand on,
# and the engine's DataClient.
file(GLOB_RECURSE COMMON_HEADERS CONFIGURE_DEPENDS lib/common/*.h)

add_library(adapter_common STATIC
        lib/common/Backoff.cpp
        lib/common/ExecutionTrackerBase.cpp
        lib/common/RestExecutionClient.cpp
        lib/common/RestFetch.cpp
        lib/common/StreamConnection.cpp
        lib/common/details/BarSubscriptions.cpp
        lib/common/details/ListLoader.cpp
)
target_sources(adapter_common PUBLIC
        FILE_SET HEADERS
        BASE_DIRS lib
        FILES ${COMMON_HEADERS}
)
target_compile_features(adapter_common PUBLIC cxx_std_23)
target_include_directories(adapter_common PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/lib)
target_link_libraries(adapter_common PUBLIC connect engine model protocol)

strict_build_mode(adapter_common)

# Bybit's V5 API.
file(GLOB_RECURSE BYBIT_HEADERS CONFIGURE_DEPENDS lib/bybit/*.h)
list(FILTER BYBIT_HEADERS EXCLUDE REGEX "/details/")

add_library(adapter_bybit STATIC
        lib/bybit/BybitExecutionClient.cpp
        lib/bybit/ExecutionTracker.cpp
        lib/bybit/InstrumentLoader.cpp
        lib/bybit/MarketFeed.cpp
        lib/bybit/PrivateFeed.cpp
        lib/bybit/SignedRest.cpp
        lib/bybit/Streams.cpp
        lib/bybit/Symbology.cpp
        lib/bybit/details/ExecutionConverter.cpp
        lib/bybit/details/HistoryLoader.cpp
        lib/bybit/details/InstrumentConverter.cpp
        lib/bybit/details/MarketConverter.cpp
        lib/bybit/details/OrderConverter.cpp
)
target_sources(adapter_bybit PUBLIC
        FILE_SET HEADERS
        BASE_DIRS lib
        FILES ${BYBIT_HEADERS}
)
target_compile_features(adapter_bybit PUBLIC cxx_std_23)
target_link_libraries(adapter_bybit PUBLIC adapter_common)

strict_build_mode(adapter_bybit)

# OKX's V5 API.
file(GLOB_RECURSE OKX_HEADERS CONFIGURE_DEPENDS lib/okx/*.h)
list(FILTER OKX_HEADERS EXCLUDE REGEX "/details/")

add_library(adapter_okx STATIC
        lib/okx/ExecutionTracker.cpp
        lib/okx/InstrumentLoader.cpp
        lib/okx/MarketFeed.cpp
        lib/okx/OkxExecutionClient.cpp
        lib/okx/PrivateFeed.cpp
        lib/okx/SignedRest.cpp
        lib/okx/Streams.cpp
        lib/okx/Symbology.cpp
        lib/okx/details/ExecutionConverter.cpp
        lib/okx/details/HistoryLoader.cpp
        lib/okx/details/InstrumentConverter.cpp
        lib/okx/details/MarketConverter.cpp
        lib/okx/details/OrderConverter.cpp
)
target_sources(adapter_okx PUBLIC
        FILE_SET HEADERS
        BASE_DIRS lib
        FILES ${OKX_HEADERS}
)
target_compile_features(adapter_okx PUBLIC cxx_std_23)
target_link_libraries(adapter_okx PUBLIC adapter_common)

strict_build_mode(adapter_okx)

if (BUILD_TESTING)
    add_subdirectory(tests)
endif ()
if (SCOOF_BUILD_EXAMPLES)
    add_subdirectory(examples)
endif ()
