# What runs strategies, whatever they are and whatever trades them: the registry that offers
# strategies by name, each with parameters of its own; the plan made of a strategy file, and what
# sets a Node up to run it on a Venue, the same live and in a backtest; and the Reporter all of
# it speaks through, so that nothing here prints. It knows no strategy and no venue: a program
# gives it both.
#
# Three libraries, so that a live program never links the simulation, nor a backtest the venues;
# and a fourth for Redis, so that a program without a dashboard never builds Boost.Redis.

# The robot itself: reporting, the strategies' registry, and the setup.
file(GLOB ROBOT_HEADERS CONFIGURE_DEPENDS lib/robot/*.h lib/robot/report/*.h lib/robot/setup/*.h lib/robot/strategy/*.h)

add_library(robot STATIC
        lib/robot/report/AsyncReporter.cpp
        lib/robot/report/ConsoleReporter.cpp
        lib/robot/setup/Setup.cpp
        lib/robot/setup/StrategyFile.cpp
        lib/robot/setup/StrategyOptions.cpp
        lib/robot/strategy/StrategyRegistry.cpp
)
target_sources(robot PUBLIC
        FILE_SET HEADERS
        BASE_DIRS lib
        FILES ${ROBOT_HEADERS}
)
target_compile_features(robot PUBLIC cxx_std_23)
target_include_directories(robot PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/lib)
# simdjson reads the strategy file, and stays out of the headers. liboutput writes the
# AsyncReporter's lines; it uses only the standard library.
target_link_libraries(robot PUBLIC engine model output PRIVATE simdjson)

strict_build_mode(robot)

# Running it live: on a LiveNode, through a real venue, until told to stop.
file(GLOB LIVE_HEADERS CONFIGURE_DEPENDS lib/robot/live/*.h)

add_library(robot_live STATIC
        lib/robot/live/RobotOptions.cpp
        lib/robot/live/RobotRunner.cpp
)
target_sources(robot_live PUBLIC
        FILE_SET HEADERS
        BASE_DIRS lib
        FILES ${LIVE_HEADERS}
)
target_link_libraries(robot_live PUBLIC robot live_common)

strict_build_mode(robot_live)

# Running it in a backtest: over files of past trades, on a simulated venue. libstore is public:
# a program says how its files are laid out in libstore's terms. libprotocol for its decimal
# parsing, which reads the amount deposited.
file(GLOB BACKTEST_HEADERS CONFIGURE_DEPENDS lib/robot/backtest/*.h)

add_library(robot_backtest STATIC
        lib/robot/backtest/BacktestOptions.cpp
        lib/robot/backtest/BacktestRunner.cpp
        lib/robot/backtest/BacktestStats.cpp
        lib/robot/backtest/ResultFiles.cpp
)
target_sources(robot_backtest PUBLIC
        FILE_SET HEADERS
        BASE_DIRS lib
        FILES ${BACKTEST_HEADERS}
)
target_link_libraries(robot_backtest PUBLIC robot sim store PRIVATE protocol)

strict_build_mode(robot_backtest)

# Publishing to Redis what the robot's trading comes to, for a dashboard to show. It reads the
# engines and keeps time by the node's clock, knowing no venue; protocol_redis writes the entries.
file(GLOB REDIS_HEADERS CONFIGURE_DEPENDS lib/robot/redis/*.h)

add_library(robot_redis STATIC
        lib/robot/redis/RedisAddon.cpp
        lib/robot/redis/RedisPublisher.cpp
)
target_sources(robot_redis PUBLIC
        FILE_SET HEADERS
        BASE_DIRS lib
        FILES ${REDIS_HEADERS}
)
target_link_libraries(robot_redis PUBLIC robot connect_redis PRIVATE protocol_redis)

strict_build_mode(robot_redis)

if (BUILD_TESTING)
    add_subdirectory(tests)
endif ()
