include(CTest)

function(add_test_executable target path)
    add_executable(${target} ${path})
    strict_build_mode(${target})

    target_compile_features(${target} PUBLIC cxx_std_23)
    target_link_libraries(${target} PRIVATE protocol GTest::gtest GTest::gtest_main)

    gtest_discover_tests(${target})
endfunction()

add_test_executable(decimal_text_test   common/decimal_text_test.cpp)
add_test_executable(bybit_parser_test   bybit/bybit_parser_test.cpp)
add_test_executable(bybit_rest_parser_test bybit/bybit_rest_parser_test.cpp)
add_test_executable(bybit_requests_test bybit/bybit_requests_test.cpp)
add_test_executable(okx_ws_parser_test  okx/okx_ws_parser_test.cpp)
add_test_executable(okx_requests_test   okx/okx_requests_test.cpp)
add_test_executable(okx_rest_parser_test okx/okx_rest_parser_test.cpp)
