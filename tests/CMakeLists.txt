include(CTest)

function(setup_test_executable target library)
    add_executable(${target} ${target}.cpp)
    target_compile_options(${target} PUBLIC -DBOOST_TEST_DYN_LINK)
    target_link_libraries(${target}  PUBLIC ${library} Boost::unit_test_framework)

    target_include_directories(${target} PUBLIC utils)
    add_test(NAME ${target} COMMAND ${target})
    if (GCOVR_FOUND)
        add_dependencies(coverage ${target})
    endif()
endfunction()

function(add_lib_test_executable target)
    setup_test_executable(${target} scoof_trading)
endfunction()

function(add_bin_test_executable target)
    setup_test_executable(${target} tradebin)
endfunction()

file(COPY test_resources DESTINATION ${CMAKE_BINARY_DIR}/tests)

add_lib_test_executable(test_server_connector)
add_lib_test_executable(test_bybit_connector)
add_lib_test_executable(test_ohlcv_csv)
add_lib_test_executable(test_backtesting)
add_lib_test_executable(test_indicators)

add_bin_test_executable(test_log_settings)