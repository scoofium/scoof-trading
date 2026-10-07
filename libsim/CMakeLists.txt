file(GLOB_RECURSE HEADERS CONFIGURE_DEPENDS lib/*.h)

# Backtesting: the simulated venues that work orders against past market data (OrderMatcher,
# SimulatedExchange, with its account), and the Backtest that replays that data through the
# engines to the strategies on a ManualClock. Apart from libengine, so that what runs live never
# links it.
add_library(sim STATIC
        lib/sim/OrderMatcher.cpp
        lib/sim/SimAccount.cpp
        lib/sim/SimulatedExchange.cpp
)
target_sources(sim PUBLIC
        FILE_SET HEADERS
        BASE_DIRS lib
        FILES ${HEADERS}
)
target_compile_features(sim PUBLIC cxx_std_23)
target_include_directories(sim PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/lib)
target_link_libraries(sim PUBLIC engine model)

strict_build_mode(sim)

if (BUILD_TESTING)
    add_subdirectory(tests)
endif ()
