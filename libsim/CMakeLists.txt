file(GLOB_RECURSE HEADERS CONFIGURE_DEPENDS lib/*.h)

# Backtesting, by folder under lib/sim: the matching of orders against past market data
# (matching/), the simulated venue that works them (exchange/) with its account (account/), the
# sources of the data replayed (data/), and the Backtest that replays it through the engines to
# the strategies on a ManualClock (backtest/). Apart from libengine, so that what runs live
# never links it.
add_library(sim STATIC
        lib/sim/account/SimAccount.cpp
        lib/sim/backtest/EquityStats.cpp
        lib/sim/backtest/ResultFiles.cpp
        lib/sim/backtest/RoundTrips.cpp
        lib/sim/backtest/TradeStats.cpp
        lib/sim/exchange/SimulatedExchange.cpp
        lib/sim/matching/OrderMatcher.cpp
)
target_sources(sim PUBLIC
        FILE_SET HEADERS
        BASE_DIRS lib
        FILES ${HEADERS}
)
target_compile_features(sim PUBLIC cxx_std_23)
target_include_directories(sim PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/lib)
target_link_libraries(sim PUBLIC engine)

strict_build_mode(sim)

if (BUILD_TESTING)
    add_subdirectory(tests)
endif ()
