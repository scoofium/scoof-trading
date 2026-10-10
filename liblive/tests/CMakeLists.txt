add_test_executable(live_loop_clock_test loop_clock_test.cpp LIBS live_common adapter_test_support)
add_test_executable(live_node_test       live_node_test.cpp  LIBS live_common adapter_test_support)

add_test_executable(bybit_data_client_test      bybit/data_client_test.cpp      LIBS live_bybit adapter_test_support connect_test_support)
add_test_executable(bybit_execution_client_test bybit/execution_client_test.cpp LIBS live_bybit adapter_test_support connect_test_support)

add_test_executable(okx_data_client_test      okx/data_client_test.cpp      LIBS live_okx adapter_test_support)
add_test_executable(okx_execution_client_test okx/execution_client_test.cpp LIBS live_okx adapter_test_support connect_test_support)

# Against Bybit and OKX themselves: `ctest -LE network` skips them.
add_test_executable(bybit_data_client_network_test bybit/data_client_network_test.cpp LIBS live_bybit LABEL network TIMEOUT 90)
add_test_executable(okx_data_client_network_test   okx/data_client_network_test.cpp   LIBS live_okx   LABEL network TIMEOUT 120)
