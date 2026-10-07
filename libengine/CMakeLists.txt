file(GLOB_RECURSE HEADERS CONFIGURE_DEPENDS lib/*.h)

# The machinery that moves the model's values: the message bus, the data engine with its cache
# and clients, the bar aggregators that build bars from ticks and the client that serves those
# bars (InternalBars), the clock they keep time by, live or in a backtest, and the indicators
# computed over the data, which bind to the bus; the execution engine, which routes orders to
# the venues' clients and keeps the orders and positions; the risk engine, which vets each order
# before it goes and stops trading from growing positions past a loss; and the base of the
# strategies that use them all.
add_library(engine INTERFACE)
target_sources(engine INTERFACE
        FILE_SET HEADERS
        BASE_DIRS lib
        FILES ${HEADERS}
)
target_compile_features(engine INTERFACE cxx_std_23)
target_include_directories(engine INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/lib)
target_link_libraries(engine INTERFACE model)

if (BUILD_TESTING)
    add_subdirectory(tests)
endif ()
if (SCOOF_BUILD_BENCHMARKS)
    add_subdirectory(bench)
endif ()
