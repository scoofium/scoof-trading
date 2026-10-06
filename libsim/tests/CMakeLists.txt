include(CTest)

function(add_sim_test target path)
    add_executable(${target} ${path})
    strict_build_mode(${target})

    target_compile_features(${target} PUBLIC cxx_std_23)
    target_link_libraries(${target} PRIVATE sim GTest::gtest GTest::gtest_main)
    target_include_directories(${target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

    gtest_discover_tests(${target})
endfunction()

add_sim_test(order_matcher_test      order_matcher_test.cpp)
add_sim_test(simulated_exchange_test simulated_exchange_test.cpp)
add_sim_test(backtest_test           backtest_test.cpp)
