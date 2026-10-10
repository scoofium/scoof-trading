add_test_executable(adapter_backoff_test           common/backoff_test.cpp           LIBS adapter_common)
add_test_executable(adapter_stream_connection_test common/stream_connection_test.cpp LIBS adapter_common connect_test_support)

add_test_executable(bybit_symbology_test            bybit/symbology_test.cpp            LIBS adapter_bybit)
add_test_executable(bybit_instrument_converter_test bybit/instrument_converter_test.cpp LIBS adapter_bybit)
add_test_executable(bybit_instrument_loader_test    bybit/instrument_loader_test.cpp    LIBS adapter_bybit)
add_test_executable(bybit_streams_test              bybit/streams_test.cpp              LIBS adapter_bybit)
add_test_executable(bybit_level1_book_test          bybit/level1_book_test.cpp          LIBS adapter_bybit)
add_test_executable(bybit_market_converter_test     bybit/market_converter_test.cpp     LIBS adapter_bybit)
add_test_executable(bybit_market_feed_test          bybit/market_feed_test.cpp          LIBS adapter_bybit connect_test_support)
add_test_executable(bybit_market_history_test       bybit/market_history_test.cpp       LIBS adapter_bybit)
add_test_executable(bybit_execution_tracker_test    bybit/execution_tracker_test.cpp    LIBS adapter_bybit)
add_test_executable(bybit_private_feed_test         bybit/private_feed_test.cpp         LIBS adapter_bybit connect_test_support)

add_test_executable(okx_symbology_test         okx/symbology_test.cpp         LIBS adapter_okx)
add_test_executable(okx_instrument_loader_test okx/instrument_loader_test.cpp LIBS adapter_okx)
add_test_executable(okx_market_feed_test       okx/market_feed_test.cpp       LIBS adapter_okx connect_test_support)
add_test_executable(okx_market_history_test    okx/market_history_test.cpp    LIBS adapter_okx)
add_test_executable(okx_execution_tracker_test okx/execution_tracker_test.cpp LIBS adapter_okx)
add_test_executable(okx_private_feed_test      okx/private_feed_test.cpp      LIBS adapter_okx connect_test_support)

# Against Bybit and OKX themselves: `ctest -LE network` skips them.
add_test_executable(bybit_instrument_loader_network_test bybit/instrument_loader_network_test.cpp LIBS adapter_bybit LABEL network TIMEOUT 90)
add_test_executable(bybit_streams_network_test           bybit/streams_network_test.cpp           LIBS adapter_bybit LABEL network TIMEOUT 60)
