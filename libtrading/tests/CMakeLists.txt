include(CTest)

function(add_test_executable target path)
    add_executable(${target} ${path})
    strict_build_mode(${target})

    target_compile_features(${target} PUBLIC cxx_std_23)
    target_link_libraries(${target} PRIVATE trading GTest::gtest GTest::gtest_main)

    gtest_discover_tests(${target})
endfunction()

add_test_executable(price_test price_test.cpp)
add_test_executable(static_string_test static_string_test.cpp)
add_test_executable(hive_test hive_test.cpp)
add_test_executable(multi_hive_test multi_hive_test.cpp)
add_test_executable(message_bus_test message_bus_test.cpp)
add_test_executable(data_engine_test data_engine_test.cpp)
add_test_executable(fix_parser_test fix_parser_test.cpp)
add_test_executable(fix_writer_test fix_writer_test.cpp)
add_test_executable(fix_codec_test fix_codec_test.cpp)
