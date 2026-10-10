add_test_executable(okx_data_client_test      data_client_test.cpp      LIBS live_okx adapter_test_support)
add_test_executable(okx_execution_client_test execution_client_test.cpp LIBS live_okx adapter_test_support connect_test_support)
add_test_executable(okx_venue_test            venue_test.cpp            LIBS live_okx)

# Against OKX itself: `ctest -LE network` skips it.
add_test_executable(okx_data_client_network_test data_client_network_test.cpp LIBS live_okx LABEL network TIMEOUT 120)
