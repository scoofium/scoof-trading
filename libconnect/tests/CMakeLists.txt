# What tests of libconnect and of the libraries built on it share: a localhost certificate, TLS
# helpers, and a WebSocket server on the loopback addresses.
add_library(connect_test_support INTERFACE)
target_include_directories(connect_test_support INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/support)
target_link_libraries(connect_test_support INTERFACE connect Boost::beast ssl crypto)
if (WIN32)
    # ScopedEnv uses std::getenv, which the CRT deprecates.
    target_compile_definitions(connect_test_support INTERFACE _CRT_SECURE_NO_WARNINGS)
endif ()

# Against servers on the loopback addresses.
add_test_executable(ws_local_test    ws/ws_local_test.cpp       LIBS connect_test_support TIMEOUT 60)
add_test_executable(https_local_test https/https_local_test.cpp LIBS connect_test_support TIMEOUT 60)

# Against real servers over the internet: `ctest -LE network` skips them.
add_test_executable(ws_client_test    ws/ws_client_test.cpp       LIBS connect_test_support LABEL network TIMEOUT 60)
add_test_executable(https_client_test https/https_client_test.cpp LIBS connect_test_support LABEL network TIMEOUT 60)
