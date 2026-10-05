include(CTest)

function(add_test_executable target path)
    add_executable(${target} ${path})
    strict_build_mode(${target})

    target_compile_features(${target} PUBLIC cxx_std_23)
    target_link_libraries(${target} PRIVATE model GTest::gtest GTest::gtest_main)

    gtest_discover_tests(${target})
endfunction()

add_test_executable(domain_test      domain/domain_test.cpp)
add_test_executable(account_test     account/account_test.cpp)
add_test_executable(instrument_test  instrument/instrument_test.cpp)
add_test_executable(bar_type_test    bar/bar_test.cpp)
add_test_executable(book_test        book/book_test.cpp)
add_test_executable(order_test       order/order_test.cpp)
add_test_executable(position_test    position/position_test.cpp)
