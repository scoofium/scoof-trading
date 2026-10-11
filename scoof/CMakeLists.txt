# The trading robot: its strategies and how it is set up, which know nothing of any venue nor of
# what runs them; then what runs it, live and in a backtest, each a library of its own so that
# the live program never links the simulation, nor the backtest the venues; then the programs.

# The robot itself: its strategies, offered by name through a registry, setting a Node up to
# trade one on a Venue, the same whatever runs the node, and the Reporter all of it speaks
# through, so that nothing here prints.
file(GLOB ROBOT_HEADERS CONFIGURE_DEPENDS lib/scoof/report/*.h lib/scoof/robot/*.h lib/scoof/strategy/*.h)

add_library(scoof STATIC
        lib/scoof/report/ConsoleReporter.cpp
        lib/scoof/robot/Setup.cpp
        lib/scoof/robot/StrategyOptions.cpp
        lib/scoof/strategy/BuiltinStrategies.cpp
        lib/scoof/strategy/EmaCross.cpp
        lib/scoof/strategy/StrategyRegistry.cpp
)
target_sources(scoof PUBLIC
        FILE_SET HEADERS
        BASE_DIRS lib
        FILES ${ROBOT_HEADERS}
)
target_compile_features(scoof PUBLIC cxx_std_23)
target_include_directories(scoof PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/lib)
# libprotocol for its decimal parsing, which reads the quantities asked for.
target_link_libraries(scoof PUBLIC engine model protocol)

strict_build_mode(scoof)

# Running it live: on a LiveNode, through a real venue, until told to stop.
file(GLOB LIVE_ROBOT_HEADERS CONFIGURE_DEPENDS lib/scoof/live_robot/*.h)

add_library(scoof_live STATIC
        lib/scoof/live_robot/RobotOptions.cpp
        lib/scoof/live_robot/RobotRunner.cpp
)
target_sources(scoof_live PUBLIC
        FILE_SET HEADERS
        BASE_DIRS lib
        FILES ${LIVE_ROBOT_HEADERS}
)
target_link_libraries(scoof_live PUBLIC scoof live_common)

strict_build_mode(scoof_live)

# Running it in a backtest: over files of past trades, on a simulated venue.
file(GLOB BACKTEST_ROBOT_HEADERS CONFIGURE_DEPENDS lib/scoof/backtest_robot/*.h)

add_library(scoof_backtesting STATIC
        lib/scoof/backtest_robot/BacktestOptions.cpp
        lib/scoof/backtest_robot/BacktestRunner.cpp
)
target_sources(scoof_backtesting PUBLIC
        FILE_SET HEADERS
        BASE_DIRS lib
        FILES ${BACKTEST_ROBOT_HEADERS}
)
target_link_libraries(scoof_backtesting PUBLIC scoof sim PRIVATE store)

strict_build_mode(scoof_backtesting)

# The programs, as the examples are: not in builds without them. The live one links every
# venue; the backtest only their adapters, for the loaders that read saved instrument lists.
if (SCOOF_BUILD_EXAMPLES)
    add_executable(scoof_robot app/main.cpp)
    strict_build_mode(scoof_robot)
    target_link_libraries(scoof_robot PRIVATE scoof_live live_bybit live_okx)

    add_executable(scoof_backtest app/backtest_main.cpp)
    strict_build_mode(scoof_backtest)
    target_link_libraries(scoof_backtest PRIVATE scoof_backtesting adapter_bybit adapter_okx)
endif ()

if (BUILD_TESTING)
    add_subdirectory(tests)
endif ()
