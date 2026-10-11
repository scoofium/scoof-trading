add_test_executable(scoof_options_test          live_robot/options_test.cpp     LIBS scoof_live)
add_test_executable(scoof_backtest_options_test backtest_robot/options_test.cpp LIBS scoof_backtesting)
# The backtest's run and report, on data of the test's own.
add_test_executable(scoof_backtest_runner_test  backtest_robot/runner_test.cpp  LIBS scoof_backtesting)
add_test_executable(scoof_reporter_test         report/reporter_test.cpp        LIBS scoof)
# In a backtest, on a venue of its own: the strategy runs on whatever venue it is given.
add_test_executable(scoof_ema_cross_test        strategy/ema_cross_test.cpp     LIBS scoof sim)
# A second strategy through the registry: parsed live, run in a backtest, so with both linked.
add_test_executable(scoof_registry_test         strategy/registry_test.cpp      LIBS scoof_live scoof_backtesting)
# The setup the live robot and its backtest share, on a backtest's node and a simulated venue.
add_test_executable(scoof_setup_test            robot/setup_test.cpp            LIBS scoof_backtesting)
