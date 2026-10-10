# Live trading: what makes the engine's clients of the venues' adapters (libadapter), and the
# node that runs the engines on them. Above both, so that the adapters know nothing of the
# engine, nor it of them.
#
# One target per venue, as the adapters are, so that an application links only the venues it
# trades, and one for what they share. A venue's details/ directory holds what its own sources
# share, so it is not among the headers it exports.

# What every venue's clients share: the engine's Clock on the event loop, its DataClient over a
# venue's market feed, its ExecutionClient over a venue's REST API and private feed, and the
# LiveNode that runs the engines and the strategies on them.
file(GLOB COMMON_HEADERS CONFIGURE_DEPENDS lib/live/*.h)

add_library(live_common STATIC
        lib/live/RestExecutionClient.cpp
)
target_sources(live_common PUBLIC
        FILE_SET HEADERS
        BASE_DIRS lib
        FILES ${COMMON_HEADERS}
)
target_compile_features(live_common PUBLIC cxx_std_23)
target_include_directories(live_common PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/lib)
target_link_libraries(live_common PUBLIC adapter_common engine)

strict_build_mode(live_common)

# Bybit's clients.
file(GLOB_RECURSE BYBIT_HEADERS CONFIGURE_DEPENDS lib/live/bybit/*.h)
list(FILTER BYBIT_HEADERS EXCLUDE REGEX "/details/")

add_library(live_bybit STATIC
        lib/live/bybit/BybitExecutionClient.cpp
        lib/live/bybit/details/OrderConverter.cpp
)
target_sources(live_bybit PUBLIC
        FILE_SET HEADERS
        BASE_DIRS lib
        FILES ${BYBIT_HEADERS}
)
target_compile_features(live_bybit PUBLIC cxx_std_23)
target_link_libraries(live_bybit PUBLIC live_common adapter_bybit)

strict_build_mode(live_bybit)

# OKX's clients.
file(GLOB_RECURSE OKX_HEADERS CONFIGURE_DEPENDS lib/live/okx/*.h)
list(FILTER OKX_HEADERS EXCLUDE REGEX "/details/")

add_library(live_okx STATIC
        lib/live/okx/OkxExecutionClient.cpp
        lib/live/okx/details/OrderConverter.cpp
)
target_sources(live_okx PUBLIC
        FILE_SET HEADERS
        BASE_DIRS lib
        FILES ${OKX_HEADERS}
)
target_compile_features(live_okx PUBLIC cxx_std_23)
target_link_libraries(live_okx PUBLIC live_common adapter_okx)

strict_build_mode(live_okx)

if (BUILD_TESTING)
    add_subdirectory(tests)
endif ()
