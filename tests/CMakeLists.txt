include(CTest)

function(add_test_executable target)
    add_executable(${target} ${target}.cpp)
    target_compile_options(${target} PUBLIC -DBOOST_TEST_DYN_LINK)
    target_link_libraries(${target} PUBLIC scoof_trading Boost::unit_test_framework)

    target_include_directories(${target} PUBLIC ../lib utils)
    add_test(NAME ${target} COMMAND ${target})
    if (GCOVR_FOUND)
        add_dependencies(coverage ${target})
    endif()
endfunction()

file(COPY test_resources DESTINATION ${CMAKE_BINARY_DIR}/tests)

add_test_executable(test_server_connector)
add_test_executable(test_okx_connector)
add_test_executable(test_ohlcv_csv)
add_test_executable(test_backtesting)