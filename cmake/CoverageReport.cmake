# The coverage report of the tests run, a script of coverage-report's (cmake/Coverage.cmake):
# cmake -DPROFDATA= -DCOV= -DPROFILES= -DOBJECTS= -DOUT= -DSOURCE= -P CoverageReport.cmake

file(GLOB raw_profiles "${PROFILES}/*.profraw")
if (NOT raw_profiles)
    message(FATAL_ERROR "No profiles in ${PROFILES}: run the tests first, as `ctest --preset coverage` does, or all of it with `cmake --workflow --preset coverage`")
endif ()
file(MAKE_DIRECTORY ${OUT})

# Merged from a list in a file, as there is one profile a test process, too many for a command
# line. A test that crashed may leave one cut short, which is passed over, so that the others
# are reported, as long as some are whole.
list(JOIN raw_profiles "\n" listed)
file(WRITE ${OUT}/profiles.txt "${listed}\n")
execute_process(
        COMMAND ${PROFDATA} merge -sparse --failure-mode=all -f ${OUT}/profiles.txt -o ${OUT}/tests.profdata
        RESULT_VARIABLE merged)
if (NOT merged EQUAL 0)
    message(FATAL_ERROR "llvm-profdata could not merge the profiles of ${PROFILES}")
endif ()

# The first binary is llvm-cov's own argument, the others each an -object of it.
file(STRINGS ${OBJECTS} objects)
list(POP_FRONT objects first)
set(object_args "")
foreach (object IN LISTS objects)
    list(APPEND object_args -object ${object})
endforeach ()
# The project's own code: not the tests, nor benchmarks, examples, or the build tree, where the
# fetched dependencies are.
set(ignored "-ignore-filename-regex=(/build/|/_deps/|/tests/|/bench/|/examples/)")
set(cov_args ${first} ${object_args} -instr-profile=${OUT}/tests.profdata ${ignored})

execute_process(COMMAND ${COV} report ${cov_args} ${SOURCE} OUTPUT_FILE ${OUT}/summary.txt RESULT_VARIABLE reported)
if (NOT reported EQUAL 0)
    message(FATAL_ERROR "llvm-cov could not report the coverage")
endif ()
execute_process(COMMAND ${COV} show ${cov_args} -format=html -output-dir=${OUT}/html -show-line-counts-or-regions -show-branches=count ${SOURCE}
        RESULT_VARIABLE shown)
execute_process(COMMAND ${COV} export ${cov_args} -format=lcov ${SOURCE} OUTPUT_FILE ${OUT}/lcov.info RESULT_VARIABLE exported)
if (NOT shown EQUAL 0 OR NOT exported EQUAL 0)
    message(FATAL_ERROR "llvm-cov could not write the HTML report or the lcov export")
endif ()

# Of each library and program, its total, as a Markdown table, for CI's summary of the run: the
# TOTAL line of a report of its directory alone, of the columns
#   TOTAL regions missed cover functions missed executed lines missed cover branches missed cover
file(GLOB libraries LIST_DIRECTORIES true RELATIVE ${SOURCE} ${SOURCE}/lib* ${SOURCE}/apps/* ${SOURCE}/scoof)
set(table "| Library | Lines | Functions | Regions | Branches |\n|---|---:|---:|---:|---:|\n")
foreach (library IN LISTS libraries)
    if (NOT IS_DIRECTORY ${SOURCE}/${library})
        continue()
    endif ()
    execute_process(COMMAND ${COV} report ${cov_args} ${SOURCE}/${library} OUTPUT_VARIABLE report RESULT_VARIABLE result ERROR_QUIET)
    string(REGEX MATCH "\nTOTAL[^\n]*" total "${report}")
    if (NOT result EQUAL 0 OR total STREQUAL "")
        continue() # none of its code ran, as of a library without tests
    endif ()
    string(REGEX REPLACE "[ \t\n]+" ";" columns "${total}")
    list(FILTER columns EXCLUDE REGEX "^$")
    list(LENGTH columns count)
    if (count LESS 13)
        continue()
    endif ()
    list(GET columns 3 regions)
    list(GET columns 6 functions)
    list(GET columns 9 lines)
    list(GET columns 12 branches)
    string(APPEND table "| ${library} | ${lines} | ${functions} | ${regions} | ${branches} |\n")
endforeach ()
file(WRITE ${OUT}/libraries.md "${table}")

file(STRINGS ${OUT}/summary.txt summary REGEX "^TOTAL")
message(STATUS "Coverage of the project's own code:\n${table}")
message(STATUS "${summary}")
message(STATUS "The report: ${OUT}/html/index.html")
