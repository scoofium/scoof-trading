# The coverage report of a Coverage build, Clang's source-based coverage: included once every
# test is added, as it reads each of their binaries. The tests write a raw profile each, under
# `profiles/` of the build tree, as the coverage test preset's LLVM_PROFILE_FILE says.
#
#   coverage-clean   removes the profiles of a run before, so that a run's are its own
#   coverage-report  merges them and writes the report to `coverage/` of the build tree: a
#                    summary of each file (summary.txt) and of each library (libraries.md), an
#                    HTML report (html/index.html), and an lcov export (lcov.info), of the
#                    project's own code alone, not the tests, benchmarks, examples or what is
#                    fetched
#
# `cmake --workflow --preset coverage` builds, runs the tests between the two, and reports.

# The tools of the compiler's own version, whose profiles they read: the format changes from one
# to the next. Ubuntu names them by their version, as llvm-profdata-21.
string(REGEX MATCH "^[0-9]+" SCOOF_CLANG_MAJOR "${CMAKE_CXX_COMPILER_VERSION}")
get_filename_component(SCOOF_COMPILER_DIR "${CMAKE_CXX_COMPILER}" DIRECTORY)
find_program(SCOOF_LLVM_PROFDATA NAMES llvm-profdata-${SCOOF_CLANG_MAJOR} llvm-profdata HINTS ${SCOOF_COMPILER_DIR} REQUIRED)
find_program(SCOOF_LLVM_COV NAMES llvm-cov-${SCOOF_CLANG_MAJOR} llvm-cov HINTS ${SCOOF_COMPILER_DIR} REQUIRED)

set(SCOOF_COVERAGE_DIR ${CMAKE_BINARY_DIR}/coverage)
set(SCOOF_PROFILES_DIR ${CMAKE_BINARY_DIR}/profiles)

# Every test's binary, a line each, known only once it is generated.
get_property(SCOOF_TESTS GLOBAL PROPERTY SCOOF_TEST_EXECUTABLES)
set(objects "")
foreach (test IN LISTS SCOOF_TESTS)
    string(APPEND objects "$<TARGET_FILE:${test}>\n")
endforeach ()
file(GENERATE OUTPUT ${SCOOF_COVERAGE_DIR}/objects.txt CONTENT "${objects}")

add_custom_target(coverage-clean
        COMMAND ${CMAKE_COMMAND} -E rm -rf ${SCOOF_PROFILES_DIR}
        COMMENT "Removing the profiles of the tests run before"
        VERBATIM)

add_custom_target(coverage-report
        COMMAND ${CMAKE_COMMAND}
            -DPROFDATA=${SCOOF_LLVM_PROFDATA}
            -DCOV=${SCOOF_LLVM_COV}
            -DPROFILES=${SCOOF_PROFILES_DIR}
            -DOBJECTS=${SCOOF_COVERAGE_DIR}/objects.txt
            -DOUT=${SCOOF_COVERAGE_DIR}
            -DSOURCE=${PROJECT_SOURCE_DIR}
            -P ${PROJECT_SOURCE_DIR}/cmake/CoverageReport.cmake
        COMMENT "Writing the coverage report of the tests run"
        VERBATIM
        USES_TERMINAL)
