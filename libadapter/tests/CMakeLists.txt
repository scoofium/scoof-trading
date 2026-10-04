include(CTest)

function(add_adapter_test target path library)
    add_executable(${target} ${path})
    strict_build_mode(${target})

    target_compile_features(${target} PUBLIC cxx_std_23)
    target_link_libraries(${target} PRIVATE ${library} GTest::gtest GTest::gtest_main)
    target_include_directories(${target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

    gtest_discover_tests(${target})
endfunction()

add_adapter_test(adapter_backoff_test common/backoff_test.cpp adapter_common)
