include(CTest)

function(add_test_executable target path)
    add_executable(${target} ${path})
    strict_build_mode(${target})

    target_compile_features(${target} PUBLIC cxx_std_23)
    target_link_libraries(${target} PRIVATE trading GTest::gtest GTest::gtest_main)

    gtest_discover_tests(${target})
endfunction()

add_test_executable(message_bus_test message_bus_test.cpp)
add_test_executable(data_engine_test data_engine_test.cpp)
add_test_executable(domain_test domain_test.cpp)
add_test_executable(account_test account_test.cpp)
add_test_executable(bar_test bar_test.cpp)
