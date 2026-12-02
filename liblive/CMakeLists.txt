# Live trading: what makes the engine's clients of the venues' adapters (libadapter), and the
# node that runs the engines on them. Above both, so that the adapters know nothing of the
# engine, nor it of them.
#
# One target per venue, as the adapters are, so that an application links only the venues it
# trades, and one for what they share. Each venue's is defined in its own directory, with
# add_venue_library() (cmake/VenueLibrary.cmake), as are its tests. A venue's details/ directory
# holds what its own sources share, so it is not among the headers it exports.

# What every venue's clients share: the engine's Clock on the event loop, its DataClient over a
# venue's market feed, its ExecutionClient over a venue's REST API and private feed, and the
# LiveNode that runs the engines and the strategies on them.
# Its own folders only: live/binance, live/bybit and live/okx are the venues' libraries.
file(GLOB COMMON_HEADERS CONFIGURE_DEPENDS lib/live/data/*.h lib/live/execution/*.h lib/live/node/*.h lib/live/venue/*.h)

add_library(live_common STATIC
        lib/live/execution/RestExecutionClient.cpp
)
target_sources(live_common PUBLIC
        FILE_SET HEADERS
        BASE_DIRS lib
        FILES ${COMMON_HEADERS}
)
target_compile_features(live_common    PUBLIC cxx_std_23)
target_include_directories(live_common PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/lib)
target_link_libraries(live_common      PUBLIC adapter_common engine)

strict_build_mode(live_common)

# The venues, a directory and a target each.
add_subdirectory(lib/live/binance)
add_subdirectory(lib/live/bybit)
add_subdirectory(lib/live/okx)

if (BUILD_TESTING)
    add_subdirectory(tests)
endif ()
