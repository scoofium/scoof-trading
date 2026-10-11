add_test_executable(order_matcher_test      matching/order_matcher_test.cpp      LIBS sim)
add_test_executable(simulated_exchange_test exchange/simulated_exchange_test.cpp LIBS sim)
add_test_executable(backtest_test           backtest/backtest_test.cpp           LIBS sim)
add_test_executable(sim_venue_test          backtest/sim_venue_test.cpp          LIBS sim)
