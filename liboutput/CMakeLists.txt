# Asynchronous output: any thread hands bytes, text or binary, to a writer that writes them to a
# file or the standard output from a thread of its own, so that no producer waits for the disk.
# On it, record files: what strategies dump for replay. Depends on nothing but the standard library.
file(GLOB_RECURSE HEADERS CONFIGURE_DEPENDS lib/*.h)
list(FILTER HEADERS EXCLUDE REGEX "/details/")

add_library(output STATIC
        lib/output/record/RecordReader.cpp
        lib/output/record/RecordWriter.cpp
        lib/output/sink/Sinks.cpp
        lib/output/writer/AsyncWriter.cpp
)
target_sources(output PUBLIC
        FILE_SET HEADERS
        BASE_DIRS lib
        FILES ${HEADERS}
)
target_compile_features(output PUBLIC cxx_std_23)
target_include_directories(output PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/lib)

strict_build_mode(output)

if (BUILD_TESTING)
    add_subdirectory(tests)
endif ()
if (SCOOF_BUILD_BENCHMARKS)
    add_subdirectory(bench)
endif ()
