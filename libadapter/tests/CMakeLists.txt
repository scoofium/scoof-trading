# The helpers the tests share are in support/, included from this directory, which
# adapter_test_support puts on the include path of the tests in the venues' directories, and of
# liblive's.
add_test_executable(adapter_backoff_test           common/stream/backoff_test.cpp           LIBS adapter_common)
add_test_executable(adapter_diff_book_sync_test    common/details/diff_book_sync_test.cpp   LIBS adapter_common)
add_test_executable(adapter_environment_test       common/environment_test.cpp              LIBS adapter_common)
add_test_executable(adapter_stream_connection_test common/stream/stream_connection_test.cpp LIBS adapter_common connect_test_support)
# What the venues' protocols share, and their enums' names.
add_test_executable(protocol_common_test common/protocol/protocol_common_test.cpp LIBS adapter_bybit adapter_okx)

add_subdirectory(binance)
add_subdirectory(bybit)
add_subdirectory(okx)
