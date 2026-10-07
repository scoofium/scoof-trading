# Against servers on the loopback addresses.
add_test_executable(ws_local_test    ws/ws_local_test.cpp       LIBS connect_test_support TIMEOUT 60)
add_test_executable(https_local_test https/https_local_test.cpp LIBS connect_test_support TIMEOUT 60)

# Against real servers over the internet: `ctest -LE network` skips them.
add_test_executable(ws_client_test    ws/ws_client_test.cpp       LIBS connect_test_support LABEL network TIMEOUT 60)
add_test_executable(https_client_test https/https_client_test.cpp LIBS connect_test_support LABEL network TIMEOUT 60)
