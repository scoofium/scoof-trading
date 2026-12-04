# Exchange adapters: each turns one venue's streams and REST API (libconnect) into the model's
# data, orders and positions (libmodel), handed on through callbacks. They know nothing of the
# engine: liblive makes its clients of them.
#
# A venue's protocol/ is its messages, parsers and request builders, without any IO: bytes in,
# messages out, and messages in, bytes out, so that they are tested on bytes alone. It includes
# nothing of libconnect, nor of the model; common/protocol/ is what the venues' protocols share,
# such as the JSON readers over simdjson and HMAC signing over BoringSSL.
#
# One target per venue, so that an application links only the venues it trades, and one for
# what they share. Each venue's is defined in its own directory, with add_venue_library()
# (cmake/VenueLibrary.cmake), as are its tests and examples. A venue's details/ directory holds
# what its own sources share, so it is not among the headers it exports; common/details/ holds
# the parts every venue's adapter is built of, which the venues' headers use, so it is.

# What every venue's adapter shares: reconnecting streams and keeping their subscriptions,
# loading instrument lists, fetching history, tracking orders, and what the private feeds hand
# on, and what the venues' protocols share.
file(GLOB_RECURSE COMMON_HEADERS CONFIGURE_DEPENDS lib/adapter/common/*.h)

add_library(adapter_common STATIC
        lib/adapter/common/details/BarSubscriptions.cpp
        lib/adapter/common/details/ListLoader.cpp
        lib/adapter/common/details/MarketStream.cpp
        lib/adapter/common/details/StreamOutage.cpp
        lib/adapter/common/execution/ExecutionTrackerBase.cpp
        lib/adapter/common/protocol/ParseBuffers.cpp
        lib/adapter/common/protocol/details/Hmac.cpp
        lib/adapter/common/rest/RestFetch.cpp
        lib/adapter/common/stream/Backoff.cpp
        lib/adapter/common/stream/StreamConnection.cpp
)
target_sources(adapter_common PUBLIC
        FILE_SET HEADERS
        BASE_DIRS lib
        FILES ${COMMON_HEADERS}
)
target_compile_features(adapter_common PUBLIC cxx_std_23)
target_include_directories(adapter_common PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/lib)
# simdjson reads the venues' JSON and BoringSSL signs their requests: neither is in a header
# that is not of details/.
target_link_libraries(adapter_common PUBLIC connect model tools PRIVATE simdjson crypto)

strict_build_mode(adapter_common)

# The venues, a directory and a target each.
add_subdirectory(lib/adapter/binance)
add_subdirectory(lib/adapter/bybit)
add_subdirectory(lib/adapter/okx)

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
if (SCOOF_BUILD_BENCHMARKS)
    add_subdirectory(bench)
endif ()
