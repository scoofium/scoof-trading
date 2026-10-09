add_executable(bybit_instruments bybit/bybit_instruments.cpp)
strict_build_mode(bybit_instruments)
target_link_libraries(bybit_instruments PRIVATE adapter_bybit)

add_executable(bybit_stream bybit/bybit_stream.cpp)
strict_build_mode(bybit_stream)
target_link_libraries(bybit_stream PRIVATE adapter_bybit)

add_executable(okx_instruments okx/okx_instruments.cpp)
strict_build_mode(okx_instruments)
target_link_libraries(okx_instruments PRIVATE adapter_okx)

add_executable(okx_stream okx/okx_stream.cpp)
strict_build_mode(okx_stream)
target_link_libraries(okx_stream PRIVATE adapter_okx)

add_executable(okx_feed okx/okx_feed.cpp)
strict_build_mode(okx_feed)
target_link_libraries(okx_feed PRIVATE adapter_okx)
add_executable(bybit_robot bybit/bybit_robot.cpp)
strict_build_mode(bybit_robot)
target_link_libraries(bybit_robot PRIVATE adapter_bybit)
