add_test_executable(bybit_symbology_test            symbology_test.cpp            LIBS adapter_bybit)
add_test_executable(bybit_instrument_converter_test instrument_converter_test.cpp LIBS adapter_bybit)
add_test_executable(bybit_instrument_loader_test    instrument_loader_test.cpp    LIBS adapter_bybit)
add_test_executable(bybit_streams_test              streams_test.cpp              LIBS adapter_bybit)
add_test_executable(bybit_level1_book_test          level1_book_test.cpp          LIBS adapter_bybit)
add_test_executable(bybit_market_converter_test     market_converter_test.cpp     LIBS adapter_bybit)
add_test_executable(bybit_market_feed_test          market_feed_test.cpp          LIBS adapter_bybit adapter_test_support connect_test_support)
add_test_executable(bybit_market_history_test       market_history_test.cpp       LIBS adapter_bybit)
add_test_executable(bybit_execution_tracker_test    execution_tracker_test.cpp    LIBS adapter_bybit)
add_test_executable(bybit_private_feed_test         private_feed_test.cpp         LIBS adapter_bybit adapter_test_support connect_test_support)

# Against Bybit itself: `ctest -LE network` skips them.
add_test_executable(bybit_instrument_loader_network_test instrument_loader_network_test.cpp LIBS adapter_bybit LABEL network TIMEOUT 90)
add_test_executable(bybit_streams_network_test           streams_network_test.cpp           LIBS adapter_bybit LABEL network TIMEOUT 60)
