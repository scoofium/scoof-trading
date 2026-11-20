# Adds the library `target` of one venue, from the directory of the venue's sources, where it is
# called: SOURCES are its .cpp files there, LIBS what it is built on, which those that link it
# get too, and PRIVATE_LIBS what only its sources use, such as simdjson for its parsers. Every header under the directory is exported, but those of its details/, which only
# its own sources share. INCLUDE_ROOT is the directory its headers are included from, the
# library's lib/, which a library that links it has on its include path already.
#
# A venue is one such call in a CMakeLists.txt of its own, so that adding one takes a directory
# and the add_subdirectory() that reaches it.
#
#   add_venue_library(target INCLUDE_ROOT dir SOURCES file... LIBS lib... [PRIVATE_LIBS lib...])
function(add_venue_library target)
    cmake_parse_arguments(PARSE_ARGV 1 VENUE "" "INCLUDE_ROOT" "SOURCES;LIBS;PRIVATE_LIBS")
    if (VENUE_UNPARSED_ARGUMENTS)
        message(FATAL_ERROR "add_venue_library(${target}): unknown arguments ${VENUE_UNPARSED_ARGUMENTS}")
    endif ()
    if (NOT VENUE_INCLUDE_ROOT OR NOT VENUE_SOURCES)
        message(FATAL_ERROR "add_venue_library(${target}): INCLUDE_ROOT and SOURCES are required")
    endif ()

    file(GLOB_RECURSE headers CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/*.h)
    list(FILTER headers EXCLUDE REGEX "/details/")

    add_library(${target} STATIC ${VENUE_SOURCES})
    target_sources(${target} PUBLIC
            FILE_SET HEADERS
            BASE_DIRS ${VENUE_INCLUDE_ROOT}
            FILES ${headers}
    )
    target_compile_features(${target} PUBLIC cxx_std_23)
    target_link_libraries(${target} PUBLIC ${VENUE_LIBS} PRIVATE ${VENUE_PRIVATE_LIBS})

    strict_build_mode(${target})
endfunction()
