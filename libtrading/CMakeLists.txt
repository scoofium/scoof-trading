file(GLOB_RECURSE HEADERS CONFIGURE_DEPENDS lib/*.h)

add_library(trading INTERFACE)
target_sources(trading INTERFACE
        FILE_SET HEADERS
        BASE_DIRS lib
        FILES ${HEADERS}
)
target_compile_features(trading INTERFACE cxx_std_23)
target_include_directories(trading INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/lib)
target_link_libraries(trading INTERFACE tools)

strict_build_mode(trading)

if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_link_libraries(trading INTERFACE stdc++exp)
endif()

add_subdirectory(tests)
add_subdirectory(bench)
