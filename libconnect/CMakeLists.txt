file(GLOB_RECURSE HEADERS CONFIGURE_DEPENDS lib/*.h)

add_library(connect STATIC
        lib/ws/WSClient.cpp
)

target_sources(connect PUBLIC
        FILE_SET HEADERS
        BASE_DIRS lib
        FILES ${HEADERS}
)
target_compile_features(connect PUBLIC cxx_std_23)
target_include_directories(connect PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/lib)
target_link_libraries(connect PRIVATE Boost::beast ssl crypto)

strict_build_mode(connect)

add_executable(ws_echo examples/ws_echo.cpp)
strict_build_mode(ws_echo)
target_link_libraries(ws_echo PRIVATE connect)

add_subdirectory(tests)
