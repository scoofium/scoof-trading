# Where programs' output goes: any thread hands bytes, text or binary, to a writer that writes
# them to a file or the standard output from a thread of its own, so that no producer waits for
# the disk; and on it, the Reporter that the robot, the collector and the downloader speak
# through, whichever console, file or test list a program gives it. On libtools alone.
file(GLOB_RECURSE HEADERS CONFIGURE_DEPENDS lib/*.h)
list(FILTER HEADERS EXCLUDE REGEX "/details/")

add_library(output STATIC
        lib/output/report/AsyncReporter.cpp
        lib/output/report/ConsoleReporter.cpp
        lib/output/report/StampedLine.cpp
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
# The report levels' names are formatted through libtools' NameFormatter.
target_link_libraries(output PUBLIC tools)

strict_build_mode(output)

if (BUILD_TESTING)
    add_subdirectory(tests)
endif ()
if (SCOOF_BUILD_BENCHMARKS)
    add_subdirectory(bench)
endif ()
