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
add_adapter_test(bybit_symbology_test bybit/symbology_test.cpp adapter_bybit)
add_adapter_test(bybit_instrument_converter_test bybit/instrument_converter_test.cpp adapter_bybit)
add_adapter_test(bybit_instrument_loader_test bybit/instrument_loader_test.cpp adapter_bybit)

# Against Bybit itself: `ctest -LE network` skips it.
add_executable(bybit_instrument_loader_network_test bybit/instrument_loader_network_test.cpp)
strict_build_mode(bybit_instrument_loader_network_test)
target_compile_features(bybit_instrument_loader_network_test PUBLIC cxx_std_23)
target_link_libraries(bybit_instrument_loader_network_test PRIVATE adapter_bybit GTest::gtest GTest::gtest_main)
gtest_discover_tests(bybit_instrument_loader_network_test PROPERTIES LABELS network TIMEOUT 90)
