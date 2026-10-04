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

# Bybit's V5 API. Header-only until its first source, the data client of milestone M1, when it
# becomes a STATIC library like adapter_common.
add_library(adapter_bybit INTERFACE)
target_compile_features(adapter_bybit INTERFACE cxx_std_23)
target_link_libraries(adapter_bybit INTERFACE adapter_common protocol)

add_subdirectory(tests)
