include(CTest)

function(add_output_test target path)
    add_executable(${target} ${path})
    strict_build_mode(${target})

    target_compile_features(${target} PUBLIC cxx_std_23)
    target_link_libraries(${target} PRIVATE output GTest::gtest GTest::gtest_main)

    gtest_discover_tests(${target} PROPERTIES TIMEOUT 120)
endfunction()

add_output_test(spsc_ring_test    spsc_ring_test.cpp)
add_output_test(async_writer_test async_writer_test.cpp)
add_output_test(record_file_test  record_file_test.cpp)
