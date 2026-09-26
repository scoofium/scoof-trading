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
