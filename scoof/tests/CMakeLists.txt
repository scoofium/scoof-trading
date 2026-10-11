# In a backtest, on a venue of its own: the strategy runs on whatever venue it is given.
add_test_executable(scoof_ema_cross_test         strategy/ema_cross_test.cpp         LIBS scoof sim)
# As the robot offers it: read from a command line as the live program does, and run as the
# backtest program runs it, so with both linked.
add_test_executable(scoof_ema_cross_factory_test strategy/ema_cross_factory_test.cpp LIBS scoof robot_live robot_backtest)
# In a backtest of a book and trades of the test's own.
add_test_executable(scoof_absorption_follow_test strategy/absorption_follow_test.cpp LIBS scoof robot_backtest)
