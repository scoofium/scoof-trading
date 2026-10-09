add_test_executable(scoof_options_test   robot/options_test.cpp     LIBS scoof)
# In a backtest, on a venue of its own: the strategy runs on whatever venue it is given.
add_test_executable(scoof_ema_cross_test strategy/ema_cross_test.cpp LIBS scoof sim)
add_test_executable(scoof_venues_test    venue/venues_test.cpp      LIBS scoof_bybit scoof_okx)
