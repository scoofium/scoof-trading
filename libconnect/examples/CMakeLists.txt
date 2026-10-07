add_executable(ws_echo ws_echo.cpp)
strict_build_mode(ws_echo)
target_link_libraries(ws_echo PRIVATE connect)

add_executable(https_get https_get.cpp)
strict_build_mode(https_get)
target_link_libraries(https_get PRIVATE connect)
