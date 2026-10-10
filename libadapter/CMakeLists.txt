# Exchange adapters: each turns one venue's streams and REST API (libconnect, libprotocol) into
# the model's data, orders and positions (libmodel), handed on through callbacks. They know
# nothing of the engine: liblive makes its clients of them.
#
# One target per venue, so that an application links only the venues it trades, and one for
# what they share. A venue's details/ directory holds what its own sources share, so it is not
# among the headers it exports; common/details/ holds the parts every venue's adapter is built
# of, which the venues' headers use, so it is.

# What every venue's adapter shares: reconnecting streams and keeping their subscriptions,
# loading instrument lists, fetching history, tracking orders, and what the private feeds hand
# on.
file(GLOB_RECURSE COMMON_HEADERS CONFIGURE_DEPENDS lib/common/*.h)

add_library(adapter_common STATIC
        lib/common/Backoff.cpp
        lib/common/ExecutionTrackerBase.cpp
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
target_link_libraries(adapter_common PUBLIC connect model protocol)

strict_build_mode(adapter_common)

# Bybit's V5 API.
file(GLOB_RECURSE BYBIT_HEADERS CONFIGURE_DEPENDS lib/bybit/*.h)
list(FILTER BYBIT_HEADERS EXCLUDE REGEX "/details/")

add_library(adapter_bybit STATIC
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
        lib/okx/PrivateFeed.cpp
        lib/okx/SignedRest.cpp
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
target_link_libraries(adapter_okx PUBLIC adapter_common)

strict_build_mode(adapter_okx)

# What the tests of the adapters and of the libraries built on them share: running a loop until
# something happens, and the venues' answers.
add_library(adapter_test_support INTERFACE)
target_include_directories(adapter_test_support INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/tests)

if (BUILD_TESTING)
    add_subdirectory(tests)
endif ()
if (SCOOF_BUILD_EXAMPLES)
    add_subdirectory(examples)
endif ()
