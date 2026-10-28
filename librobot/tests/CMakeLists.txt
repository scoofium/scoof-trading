# With strategies of the tests' own (support/test_strategies.h): the robot knows none.
add_test_executable(robot_reporter_test             report/reporter_test.cpp      LIBS robot)
add_test_executable(robot_registry_test             strategy/registry_test.cpp    LIBS robot)
# On a backtest's node and a simulated venue.
add_test_executable(robot_setup_test                setup/setup_test.cpp          LIBS robot sim)
add_test_executable(robot_strategy_file_test        setup/strategy_file_test.cpp  LIBS robot)
add_test_executable(robot_options_test              live/options_test.cpp         LIBS robot_live)
add_test_executable(robot_backtest_options_test     backtest/options_test.cpp     LIBS robot_backtest)
add_test_executable(robot_backtest_instruments_test backtest/instruments_test.cpp LIBS robot_backtest)
add_test_executable(robot_backtest_runner_test      backtest/runner_test.cpp      LIBS robot_backtest)
add_test_executable(robot_backtest_stats_test       backtest/stats_test.cpp       LIBS robot_backtest)
# Against a local Redis-speaking server (connect_test_support's RedisTestServer).
add_test_executable(robot_redis_publisher_test      redis/publisher_test.cpp      LIBS robot_redis connect_test_support TIMEOUT 60)
