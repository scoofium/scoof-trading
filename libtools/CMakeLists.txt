file(GLOB_RECURSE HEADERS CONFIGURE_DEPENDS lib/*.h)

# Header-only. Error.cpp is not built: nothing uses Error.h yet.
add_library(tools INTERFACE)
target_sources(tools INTERFACE
        FILE_SET HEADERS
        BASE_DIRS lib
        FILES ${HEADERS}
)
target_compile_features(tools INTERFACE cxx_std_23)
target_include_directories(tools INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/lib)

if (BUILD_TESTING)
    add_subdirectory(tests)
endif ()
if (SCOOF_BUILD_BENCHMARKS)
    add_subdirectory(bench)
endif ()
