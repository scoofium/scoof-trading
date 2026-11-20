# Its protocol, on bytes alone.
add_test_executable(bybit_ws_parser_test      protocol/bybit_ws_parser_test.cpp      LIBS adapter_bybit adapter_test_support)
add_test_executable(bybit_rest_parser_test    protocol/bybit_rest_parser_test.cpp    LIBS adapter_bybit adapter_test_support)
add_test_executable(bybit_requests_test       protocol/bybit_requests_test.cpp       LIBS adapter_bybit)
add_test_executable(bybit_trade_requests_test protocol/bybit_trade_requests_test.cpp LIBS adapter_bybit)

add_test_executable(bybit_symbology_test            instrument/symbology_test.cpp            LIBS adapter_bybit)
add_test_executable(bybit_instrument_converter_test instrument/instrument_converter_test.cpp LIBS adapter_bybit)
add_test_executable(bybit_instrument_loader_test    instrument/instrument_loader_test.cpp    LIBS adapter_bybit)
add_test_executable(bybit_streams_test              feed/streams_test.cpp                    LIBS adapter_bybit)
add_test_executable(bybit_level1_book_test          feed/level1_book_test.cpp                LIBS adapter_bybit)
add_test_executable(bybit_market_converter_test     feed/market_converter_test.cpp           LIBS adapter_bybit)
add_test_executable(bybit_market_feed_test          feed/market_feed_test.cpp                LIBS adapter_bybit adapter_test_support connect_test_support)
add_test_executable(bybit_market_history_test       feed/market_history_test.cpp             LIBS adapter_bybit)
add_test_executable(bybit_execution_tracker_test    execution/execution_tracker_test.cpp     LIBS adapter_bybit)
add_test_executable(bybit_private_feed_test         feed/private_feed_test.cpp               LIBS adapter_bybit adapter_test_support connect_test_support)

# Against Bybit itself: `ctest -LE network` skips them.
add_test_executable(bybit_instrument_loader_network_test instrument/instrument_loader_network_test.cpp LIBS adapter_bybit LABEL network TIMEOUT 90)
add_test_executable(bybit_streams_network_test           feed/streams_network_test.cpp                 LIBS adapter_bybit LABEL network TIMEOUT 60)
