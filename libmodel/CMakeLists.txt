file(GLOB_RECURSE HEADERS CONFIGURE_DEPENDS lib/*.h)

# The trading domain's values: currencies, prices and quantities, instruments, account balances,
# ticks, bars, order books with the deltas that update them, and orders, their fills and the
# positions those make. Nothing here runs; the engine moves these values around. The larger
# methods of the types that change as events reach them, orders, positions and order books, are
# compiled here, so that every library that includes them does not compile them again.
add_library(model STATIC
        lib/model/book/OrderBook.cpp
        lib/model/book/OrderBookDeltas.cpp
        lib/model/instrument/Instruments.cpp
        lib/model/order/Order.cpp
        lib/model/position/Position.cpp
)
target_sources(model PUBLIC
        FILE_SET HEADERS
        BASE_DIRS lib
        FILES ${HEADERS}
)
target_compile_features(model PUBLIC cxx_std_23)
target_include_directories(model PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/lib)
target_link_libraries(model PUBLIC tools)

if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_link_libraries(model PUBLIC stdc++exp)
endif()

strict_build_mode(model)

if (BUILD_TESTING)
    add_subdirectory(tests)
endif ()
if (SCOOF_BUILD_BENCHMARKS)
    add_subdirectory(bench)
endif ()
