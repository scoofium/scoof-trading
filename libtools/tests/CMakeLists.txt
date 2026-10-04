include(CTest)

function(add_tools_test target path)
    add_executable(${target} ${path})
    strict_build_mode(${target})

    target_compile_features(${target} PUBLIC cxx_std_23)
    target_link_libraries(${target} PRIVATE tools GTest::gtest GTest::gtest_main)

    gtest_discover_tests(${target})
endfunction()

add_tools_test(fixed_test         decimal/fixed_test.cpp)
add_tools_test(fixed_arithmetic_test decimal/fixed_arithmetic_test.cpp)
add_tools_test(hive_test          hive/hive_test.cpp)
add_tools_test(multi_hive_test    hive/multi_hive_test.cpp)
add_tools_test(fixed_cstring_test str/fixed_cstring_test.cpp)
add_tools_test(cstring_test       str/cstring_test.cpp)
add_tools_test(string_hash_test   str/string_hash_test.cpp)
add_tools_test(cstream_test       str/cstream_test.cpp)
