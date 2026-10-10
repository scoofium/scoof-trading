add_test_executable(bybit_data_client_test      data_client_test.cpp      LIBS live_bybit adapter_test_support connect_test_support)
add_test_executable(bybit_execution_client_test execution_client_test.cpp LIBS live_bybit adapter_test_support connect_test_support)
add_test_executable(bybit_venue_test            venue_test.cpp            LIBS live_bybit)

# Against Bybit itself: `ctest -LE network` skips it.
add_test_executable(bybit_data_client_network_test data_client_network_test.cpp LIBS live_bybit LABEL network TIMEOUT 90)
