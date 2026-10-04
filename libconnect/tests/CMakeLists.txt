include(CTest)

# What tests of libconnect and of the libraries built on it share: a localhost certificate, TLS
# helpers, and a WebSocket server on the loopback addresses.
add_library(connect_test_support INTERFACE)
target_include_directories(connect_test_support INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/support)
target_link_libraries(connect_test_support INTERFACE connect Boost::beast ssl crypto)

# Tests that talk to real servers over the internet; `ctest -LE network` skips them.
function(add_network_test target path)
    add_executable(${target} ${path})
    strict_build_mode(${target})

    target_compile_features(${target} PUBLIC cxx_std_23)
    target_link_libraries(${target} PRIVATE connect_test_support GTest::gtest GTest::gtest_main)
    target_include_directories(${target} PRIVATE .)

    gtest_discover_tests(${target} PROPERTIES LABELS network TIMEOUT 60)
endfunction()

# Tests that need no network.
function(add_local_test target path)
    add_executable(${target} ${path})
    strict_build_mode(${target})

    target_compile_features(${target} PUBLIC cxx_std_23)
    target_link_libraries(${target} PRIVATE connect GTest::gtest GTest::gtest_main)

    gtest_discover_tests(${target} PROPERTIES TIMEOUT 60)
endfunction()

add_local_test(io_context_test     io/io_context_test.cpp)

add_network_test(ws_client_test    ws/ws_client_test.cpp)
add_network_test(ws_local_test     ws/ws_local_test.cpp)

add_network_test(https_client_test https/https_client_test.cpp)
add_network_test(https_local_test  https/https_local_test.cpp)
