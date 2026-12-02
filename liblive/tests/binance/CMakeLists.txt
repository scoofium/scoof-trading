add_test_executable(binance_execution_client_test execution_client_test.cpp LIBS live_binance adapter_test_support connect_test_support)
add_test_executable(binance_venue_test            venue_test.cpp            LIBS live_binance)
