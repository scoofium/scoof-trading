add_executable(okx_instruments okx_instruments.cpp)
strict_build_mode(okx_instruments)
target_link_libraries(okx_instruments PRIVATE adapter_okx)

add_executable(okx_stream okx_stream.cpp)
strict_build_mode(okx_stream)
target_link_libraries(okx_stream PRIVATE adapter_okx)

add_executable(okx_feed okx_feed.cpp)
strict_build_mode(okx_feed)
target_link_libraries(okx_feed PRIVATE adapter_okx)
