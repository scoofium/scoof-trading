# scoof_csv: the rows of Parquet files, as CSV, to the standard output, as they are stored. The
# dump is libstore's (store/csv/CsvDump.h), which keeps Arrow private; the library here is the
# command line, and the program what runs it. It knows no venue, so links no adapter.
file(GLOB CSV_HEADERS CONFIGURE_DEPENDS lib/csv/*.h)

add_library(csv STATIC
        lib/csv/CsvToolOptions.cpp
)
target_sources(csv PUBLIC
        FILE_SET HEADERS
        BASE_DIRS lib
        FILES ${CSV_HEADERS}
)
target_compile_features(csv PUBLIC cxx_std_23)
target_include_directories(csv PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/lib)
target_link_libraries(csv PUBLIC store tools)

strict_build_mode(csv)

# The program, as the examples are: not in builds without them.
if (SCOOF_BUILD_EXAMPLES)
    add_executable(scoof_csv app/main.cpp)
    strict_build_mode(scoof_csv)
    target_link_libraries(scoof_csv PRIVATE csv)
endif ()

if (BUILD_TESTING)
    add_subdirectory(tests)
endif ()
