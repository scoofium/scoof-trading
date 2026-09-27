include(CTest)

# Tests that talk to real servers over the internet; `ctest -LE network` skips them.
function(add_network_test target path)
    add_executable(${target} ${path})
    strict_build_mode(${target})

    target_compile_features(${target} PUBLIC cxx_std_23)
    target_link_libraries(${target} PRIVATE connect GTest::gtest GTest::gtest_main)

    gtest_discover_tests(${target} PROPERTIES LABELS network TIMEOUT 60)
endfunction()

add_network_test(ws_client_test ws_client_test.cpp)

# Tests against a local server; they run without internet access.
add_executable(ws_keepalive_test ws_keepalive_test.cpp)
strict_build_mode(ws_keepalive_test)
target_compile_features(ws_keepalive_test PUBLIC cxx_std_23)
target_link_libraries(ws_keepalive_test PRIVATE connect Boost::beast ssl crypto GTest::gtest GTest::gtest_main)
gtest_discover_tests(ws_keepalive_test PROPERTIES TIMEOUT 60)
