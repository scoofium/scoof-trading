file(GLOB_RECURSE HEADERS CONFIGURE_DEPENDS lib/*.h)

# The machinery that moves the model's values: the message bus, the data engine with its cache
# and clients, the bar aggregators that build bars from ticks, and the indicators computed over
# them, which bind to the bus.
add_library(engine INTERFACE)
target_sources(engine INTERFACE
        FILE_SET HEADERS
        BASE_DIRS lib
        FILES ${HEADERS}
)
target_compile_features(engine INTERFACE cxx_std_23)
target_include_directories(engine INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/lib)
target_link_libraries(engine INTERFACE model)

strict_build_mode(engine)

add_subdirectory(tests)
add_subdirectory(bench)
