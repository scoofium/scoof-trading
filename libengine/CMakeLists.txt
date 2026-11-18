file(GLOB_RECURSE HEADERS CONFIGURE_DEPENDS lib/*.h)

# The machinery that moves the model's values: the message bus, the data engine with its cache
# and clients, the bar aggregators that build bars from ticks and the client that serves those
# bars (InternalBars), the clock they keep time by, live or in a backtest, and the indicators
# computed over the data, which bind to the bus; the execution engine, which routes orders to
# the venues' clients and keeps the orders and positions; the risk engine, which vets each order
# before it goes and stops trading from growing positions past a loss; and the base of the
# strategies that use them all.
#
# What is templated over the market-data types (the bus, the data engine, the node, the
# strategies' base) stays in its headers. What is not, the execution and risk engines, the bar
# aggregators, the manual clock and the indicators, is compiled here, so that every library that
# includes them does not compile it again. Its details/ are exported with the rest, as the
# templates in its headers include them.
add_library(engine STATIC
        lib/engine/aggregator/BarAggregator.cpp
        lib/engine/aggregator/BarAggregatorFactory.cpp
        lib/engine/aggregator/BarBuilder.cpp
        lib/engine/aggregator/TickBarAggregator.cpp
        lib/engine/aggregator/TimeBarAggregator.cpp
        lib/engine/aggregator/ValueBarAggregator.cpp
        lib/engine/aggregator/VolumeBarAggregator.cpp
        lib/engine/execution/ExecutionClient.cpp
        lib/engine/execution/ExecutionEngine.cpp
        lib/engine/indicator/Absorption.cpp
        lib/engine/indicator/Bollinger.cpp
        lib/engine/indicator/Crossover.cpp
        lib/engine/indicator/Ema.cpp
        lib/engine/indicator/LiquidationFlow.cpp
        lib/engine/indicator/Macd.cpp
        lib/engine/indicator/Rsi.cpp
        lib/engine/indicator/details/RollingStats.cpp
        lib/engine/risk/RiskEngine.cpp
        lib/engine/time/ManualClock.cpp
)
target_sources(engine PUBLIC
        FILE_SET HEADERS
        BASE_DIRS lib
        FILES ${HEADERS}
)
target_compile_features(engine PUBLIC cxx_std_23)
target_include_directories(engine PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/lib)
target_link_libraries(engine PUBLIC model)

strict_build_mode(engine)

if (BUILD_TESTING)
    add_subdirectory(tests)
endif ()
if (SCOOF_BUILD_BENCHMARKS)
    add_subdirectory(bench)
endif ()
