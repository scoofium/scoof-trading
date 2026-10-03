include(CTest)

function(add_test_executable target path)
    add_executable(${target} ${path})
    strict_build_mode(${target})

    target_compile_features(${target} PUBLIC cxx_std_23)
    target_link_libraries(${target} PRIVATE trading GTest::gtest GTest::gtest_main)

    gtest_discover_tests(${target})
endfunction()

add_test_executable(message_bus_test bus/message_bus_test.cpp)
add_test_executable(data_engine_test data/data_engine_test.cpp)
add_test_executable(domain_test      domain/domain_test.cpp)
add_test_executable(account_test     account/account_test.cpp)
add_test_executable(bar_test         bar/bar_test.cpp)
