include(CTest)

add_executable(io_context_test io_context_test.cpp)
strict_build_mode(io_context_test)
target_compile_features(io_context_test PUBLIC cxx_std_23)
target_link_libraries(io_context_test PRIVATE io GTest::gtest GTest::gtest_main)
gtest_discover_tests(io_context_test PROPERTIES TIMEOUT 60)

add_executable(signal_watch_test signal_watch_test.cpp)
strict_build_mode(signal_watch_test)
target_compile_features(signal_watch_test PUBLIC cxx_std_23)
target_link_libraries(signal_watch_test PRIVATE io GTest::gtest GTest::gtest_main)
gtest_discover_tests(signal_watch_test PROPERTIES TIMEOUT 60)
