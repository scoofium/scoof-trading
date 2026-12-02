# Its protocol, on bytes alone.
add_test_executable(binance_ws_parser_test   protocol/binance_ws_parser_test.cpp   LIBS adapter_binance adapter_test_support)
add_test_executable(binance_rest_parser_test protocol/binance_rest_parser_test.cpp LIBS adapter_binance adapter_test_support)
add_test_executable(binance_requests_test    protocol/binance_requests_test.cpp    LIBS adapter_binance)

add_test_executable(binance_symbology_test         instrument/symbology_test.cpp         LIBS adapter_binance)
add_test_executable(binance_instrument_loader_test instrument/instrument_loader_test.cpp LIBS adapter_binance adapter_test_support)
add_test_executable(binance_market_feed_test       feed/market_feed_test.cpp             LIBS adapter_binance adapter_test_support connect_test_support)
add_test_executable(binance_market_history_test    feed/market_history_test.cpp          LIBS adapter_binance adapter_test_support)
add_test_executable(binance_private_feed_test      feed/private_feed_test.cpp            LIBS adapter_binance adapter_test_support connect_test_support)
add_test_executable(binance_execution_tracker_test execution/execution_tracker_test.cpp  LIBS adapter_binance adapter_test_support)

# Against Binance itself: `ctest -LE network` skips them.
add_test_executable(binance_instrument_loader_network_test instrument/instrument_loader_network_test.cpp LIBS adapter_binance LABEL network TIMEOUT 90)
add_test_executable(binance_market_feed_network_test       feed/market_feed_network_test.cpp             LIBS adapter_binance LABEL network TIMEOUT 120)
