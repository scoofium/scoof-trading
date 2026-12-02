add_test_executable(live_loop_clock_test node/loop_clock_test.cpp LIBS live_common adapter_test_support)
add_test_executable(live_node_test       node/live_node_test.cpp  LIBS live_common adapter_test_support)
# The venues on one node, so with all linked.
add_test_executable(live_venues_test venue/venues_test.cpp LIBS live_binance live_bybit live_okx)

add_subdirectory(binance)
add_subdirectory(bybit)
add_subdirectory(okx)
