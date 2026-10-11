add_test_executable(scoof_options_test          live_robot/options_test.cpp     LIBS scoof_live)
add_test_executable(scoof_backtest_options_test backtest_robot/options_test.cpp LIBS scoof_backtesting)
# In a backtest, on a venue of its own: the strategy runs on whatever venue it is given.
add_test_executable(scoof_ema_cross_test        strategy/ema_cross_test.cpp     LIBS scoof sim)
# The setup the live robot and its backtest share, on a backtest's node and a simulated venue.
add_test_executable(scoof_setup_test            robot/setup_test.cpp            LIBS scoof_backtesting)
