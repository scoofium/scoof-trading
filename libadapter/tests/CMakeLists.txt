# The helpers the tests share are included from this directory, which adapter_test_support puts
# on the include path of the tests in the venues' directories.
add_test_executable(adapter_backoff_test           common/backoff_test.cpp           LIBS adapter_common)
add_test_executable(adapter_environment_test       common/environment_test.cpp       LIBS adapter_common)
add_test_executable(adapter_stream_connection_test common/stream_connection_test.cpp LIBS adapter_common connect_test_support)

add_subdirectory(bybit)
add_subdirectory(okx)
