# In a backtest, on a venue of its own: the strategy runs on whatever venue it is given.
add_test_executable(scoof_ema_cross_test         strategy/ema_cross_test.cpp         LIBS scoof sim)
# As the robot offers it: read from a strategy file, and run as the backtest program runs it.
add_test_executable(scoof_ema_cross_factory_test strategy/ema_cross_factory_test.cpp LIBS scoof robot_backtest)
# It reads the strategy files shipped, to keep them ones the robot runs.
target_compile_definitions(scoof_ema_cross_factory_test PRIVATE SCOOF_CONFIG_DIR="${PROJECT_SOURCE_DIR}/scoof/config")
# In a backtest of a book and trades of the test's own.
add_test_executable(scoof_absorption_follow_test strategy/absorption_follow_test.cpp LIBS scoof robot_backtest)
# On a pair, on a venue the test plays, which charges fees in the base currency as Bybit does.
add_test_executable(scoof_position_holder_test   strategy/position_holder_test.cpp   LIBS scoof)
