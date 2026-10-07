file(GLOB_RECURSE HEADERS CONFIGURE_DEPENDS lib/*.h)

# The trading domain's values: currencies, prices and quantities, instruments, account balances,
# ticks, bars, order books with the deltas that update them, and orders, their fills and the
# positions those make. Nothing here runs; the engine moves these values around.
add_library(model INTERFACE)
target_sources(model INTERFACE
        FILE_SET HEADERS
        BASE_DIRS lib
        FILES ${HEADERS}
)
target_compile_features(model INTERFACE cxx_std_23)
target_include_directories(model INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/lib)
target_link_libraries(model INTERFACE tools)

if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_link_libraries(model INTERFACE stdc++exp)
endif()

if (BUILD_TESTING)
    add_subdirectory(tests)
endif ()
if (SCOOF_BUILD_BENCHMARKS)
    add_subdirectory(bench)
endif ()
