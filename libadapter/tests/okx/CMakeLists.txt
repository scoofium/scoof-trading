# Its protocol, on bytes alone.
add_test_executable(okx_ws_parser_test      protocol/okx_ws_parser_test.cpp      LIBS adapter_okx adapter_test_support)
add_test_executable(okx_rest_parser_test    protocol/okx_rest_parser_test.cpp    LIBS adapter_okx adapter_test_support)
add_test_executable(okx_requests_test       protocol/okx_requests_test.cpp       LIBS adapter_okx)
add_test_executable(okx_trade_requests_test protocol/okx_trade_requests_test.cpp LIBS adapter_okx)

add_test_executable(okx_symbology_test         instrument/symbology_test.cpp         LIBS adapter_okx)
add_test_executable(okx_instrument_loader_test instrument/instrument_loader_test.cpp LIBS adapter_okx adapter_test_support)
add_test_executable(okx_contract_sizing_test   instrument/contract_sizing_test.cpp   LIBS adapter_okx)
add_test_executable(okx_market_feed_test       feed/market_feed_test.cpp             LIBS adapter_okx adapter_test_support connect_test_support)
add_test_executable(okx_market_history_test    feed/market_history_test.cpp          LIBS adapter_okx adapter_test_support)
add_test_executable(okx_execution_tracker_test execution/execution_tracker_test.cpp  LIBS adapter_okx adapter_test_support)
add_test_executable(okx_private_feed_test      feed/private_feed_test.cpp            LIBS adapter_okx adapter_test_support connect_test_support)
