# The inspector: what Parquet files hold, from their footers alone: their rows, the instrument
# their metadata holds, their columns and the times they span, and of a directory, what of its
# files does not hold together. The library is what inspects and reports; the program reads its
# command line. It knows no venue, as a file says what it is of, so links no adapter.
file(GLOB INSPECTOR_HEADERS CONFIGURE_DEPENDS lib/inspector/*.h)

add_library(inspector STATIC
        lib/inspector/DirectoryInspection.cpp
        lib/inspector/InspectedFile.cpp
        lib/inspector/InspectorOptions.cpp
        lib/inspector/Report.cpp
)
target_sources(inspector PUBLIC
        FILE_SET HEADERS
        BASE_DIRS lib
        FILES ${INSPECTOR_HEADERS}
)
target_compile_features(inspector PUBLIC cxx_std_23)
target_include_directories(inspector PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/lib)
target_link_libraries(inspector PUBLIC cli model store)

strict_build_mode(inspector)

# The program, as the examples are: not in builds without them.
if (SCOOF_BUILD_EXAMPLES)
    add_executable(scoof_inspector app/main.cpp)
    strict_build_mode(scoof_inspector)
    target_link_libraries(scoof_inspector PRIVATE inspector)
endif ()

if (BUILD_TESTING)
    add_subdirectory(tests)
endif ()
