include(CTest)

function(add_adapter_test target path library)
    add_executable(${target} ${path})
    strict_build_mode(${target})

    target_compile_features(${target} PUBLIC cxx_std_23)
    target_link_libraries(${target} PRIVATE ${library} GTest::gtest GTest::gtest_main)
    target_include_directories(${target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

    gtest_discover_tests(${target})
endfunction()

add_adapter_test(adapter_backoff_test common/backoff_test.cpp adapter_common)
add_adapter_test(adapter_stream_connection_test common/stream_connection_test.cpp adapter_common)
target_link_libraries(adapter_stream_connection_test PRIVATE connect_test_support)
add_adapter_test(bybit_symbology_test bybit/symbology_test.cpp adapter_bybit)
add_adapter_test(bybit_instrument_converter_test bybit/instrument_converter_test.cpp adapter_bybit)
add_adapter_test(bybit_instrument_loader_test bybit/instrument_loader_test.cpp adapter_bybit)
add_adapter_test(bybit_streams_test bybit/streams_test.cpp adapter_bybit)
add_adapter_test(bybit_level1_book_test bybit/level1_book_test.cpp adapter_bybit)
add_adapter_test(bybit_market_converter_test bybit/market_converter_test.cpp adapter_bybit)
add_adapter_test(bybit_market_feed_test bybit/market_feed_test.cpp adapter_bybit)
target_link_libraries(bybit_market_feed_test PRIVATE connect_test_support)
add_adapter_test(bybit_market_history_test bybit/market_history_test.cpp adapter_bybit)
add_adapter_test(bybit_execution_tracker_test bybit/execution_tracker_test.cpp adapter_bybit)

add_adapter_test(okx_symbology_test okx/symbology_test.cpp adapter_okx)
add_adapter_test(okx_instrument_loader_test okx/instrument_loader_test.cpp adapter_okx)
add_adapter_test(okx_market_feed_test okx/market_feed_test.cpp adapter_okx)
target_link_libraries(okx_market_feed_test PRIVATE connect_test_support)
add_adapter_test(okx_market_history_test okx/market_history_test.cpp adapter_okx)
add_adapter_test(okx_execution_tracker_test okx/execution_tracker_test.cpp adapter_okx)

# Against Bybit itself: `ctest -LE network` skips it.
add_executable(bybit_instrument_loader_network_test bybit/instrument_loader_network_test.cpp)
strict_build_mode(bybit_instrument_loader_network_test)
target_compile_features(bybit_instrument_loader_network_test PUBLIC cxx_std_23)
target_link_libraries(bybit_instrument_loader_network_test PRIVATE adapter_bybit GTest::gtest GTest::gtest_main)
gtest_discover_tests(bybit_instrument_loader_network_test PROPERTIES LABELS network TIMEOUT 90)

add_executable(bybit_streams_network_test bybit/streams_network_test.cpp)
strict_build_mode(bybit_streams_network_test)
target_compile_features(bybit_streams_network_test PUBLIC cxx_std_23)
target_link_libraries(bybit_streams_network_test PRIVATE adapter_bybit GTest::gtest GTest::gtest_main)
gtest_discover_tests(bybit_streams_network_test PROPERTIES LABELS network TIMEOUT 60)

add_executable(bybit_data_client_network_test bybit/data_client_network_test.cpp)
strict_build_mode(bybit_data_client_network_test)
target_compile_features(bybit_data_client_network_test PUBLIC cxx_std_23)
target_link_libraries(bybit_data_client_network_test PRIVATE adapter_bybit GTest::gtest GTest::gtest_main)
gtest_discover_tests(bybit_data_client_network_test PROPERTIES LABELS network TIMEOUT 90)

# Against OKX itself: `ctest -LE network` skips it.
add_executable(okx_data_client_network_test okx/data_client_network_test.cpp)
strict_build_mode(okx_data_client_network_test)
target_compile_features(okx_data_client_network_test PUBLIC cxx_std_23)
target_link_libraries(okx_data_client_network_test PRIVATE adapter_okx GTest::gtest GTest::gtest_main)
gtest_discover_tests(okx_data_client_network_test PROPERTIES LABELS network TIMEOUT 120)
