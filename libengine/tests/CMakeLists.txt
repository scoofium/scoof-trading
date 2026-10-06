include(CTest)

function(add_test_executable target path)
    add_executable(${target} ${path})
    strict_build_mode(${target})

    target_compile_features(${target} PUBLIC cxx_std_23)
    target_link_libraries(${target} PRIVATE engine GTest::gtest GTest::gtest_main)
    target_include_directories(${target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

    gtest_discover_tests(${target})
endfunction()

add_test_executable(message_bus_test   bus/message_bus_test.cpp)
add_test_executable(data_engine_test   data/data_engine_test.cpp)
add_test_executable(internal_bars_test data/internal_bars_test.cpp)
add_test_executable(aggregator_test    aggregator/aggregator_test.cpp)
add_test_executable(indicator_test     indicator/indicator_test.cpp)
add_test_executable(manual_clock_test  time/manual_clock_test.cpp)
add_test_executable(strategy_test      strategy/strategy_test.cpp)
add_test_executable(execution_engine_test execution/execution_engine_test.cpp)
add_test_executable(risk_engine_test      risk/risk_engine_test.cpp)
