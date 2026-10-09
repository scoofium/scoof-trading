include(FetchContent)
include(ExternalProject)

# Apache Arrow's C++ libraries, for Parquet: only the Parquet reader and what it needs, as static
# libraries, with the compression codecs Parquet files are written with in practice.
#
# FetchContent only downloads the source: Arrow's build cannot be a subdirectory of another
# project's, as it finds its own scripts and modules from CMAKE_SOURCE_DIR. ExternalProject
# builds it as a project of its own instead, which keeps the build type's flags (sanitizers,
# coverage, -Werror) and LTO off its code too: it is built optimized, once per build tree, with
# the same compilers. Its own dependencies (Thrift and the codecs) it builds itself, into one
# more static library, arrow_bundled_dependencies, from the archives downloaded below.
FetchContent_Declare(
        arrow
        URL https://github.com/apache/arrow/releases/download/apache-arrow-25.0.1/apache-arrow-25.0.1.tar.gz
        URL_HASH SHA256=43d5de0a581f43cf63a2c06b4dcf13b9ff6fcd800f023324596e5781093bc500
        # No CMakeLists.txt there, so FetchContent_MakeAvailable() downloads without adding it.
        SOURCE_SUBDIR download-only
)
FetchContent_MakeAvailable(arrow)

# Arrow's own dependencies, downloaded here, at configure time, as every other one is, rather
# than by Arrow's build: there, a failed download fails the build minutes in, and Thrift's comes
# through a redirect to whichever Apache mirror answers. Their versions, hashes and URLs are
# those Arrow pins in its cpp/thirdparty/versions.txt, so they follow it when it is updated.
# Arrow's build takes each archive from the file named by its ARROW_<NAME>_URL variable, and
# checks its hash again. Builds share them when this names one directory for all.
set(SCOOF_ARROW_THIRDPARTY_DIR ${CMAKE_BINARY_DIR}/_deps/arrow-thirdparty CACHE PATH "Where the archives of Arrow's own dependencies are downloaded to")

# The ones a Parquet reader with these codecs needs: Boost for Thrift, RapidJSON and xsimd
# headers. Another Arrow component turned on below may need more, which Arrow then downloads.
set(arrow_thirdparty BOOST LZ4 RAPIDJSON SNAPPY THRIFT XSIMD ZLIB ZSTD)

file(STRINGS ${arrow_SOURCE_DIR}/cpp/thirdparty/versions.txt arrow_versions_txt)
foreach (line IN LISTS arrow_versions_txt)
    if (line MATCHES "^(ARROW_[A-Z0-9_]+_BUILD_(VERSION|SHA256_CHECKSUM))=(.+)$")
        set(${CMAKE_MATCH_1} ${CMAKE_MATCH_3})
    endif ()
endforeach ()

set(arrow_thirdparty_env)
foreach (name IN LISTS arrow_thirdparty)
    set(entry)
    foreach (line IN LISTS arrow_versions_txt)
        if (line MATCHES "^ *\"ARROW_${name}_URL ([^ ]+) ([^\"]+)\"")
            set(entry ${CMAKE_MATCH_1} ${CMAKE_MATCH_2})
            break()
        endif ()
    endforeach ()
    if (NOT entry OR NOT ARROW_${name}_BUILD_SHA256_CHECKSUM)
        message(FATAL_ERROR "Arrow's versions.txt has no URL or SHA256 for ${name}")
    endif ()
    # The file name and URL are written with the shell's ${ARROW_..._VERSION}, which CMake's
    # own syntax expands the same.
    list(GET entry 0 archive)
    list(GET entry 1 url)
    string(CONFIGURE ${archive} archive)
    string(CONFIGURE ${url} url)
    set(urls ${url})
    if (name STREQUAL "THRIFT")
        # Apache's archive keeps every release, after the mirrors have dropped it.
        list(APPEND urls https://archive.apache.org/dist/thrift/${ARROW_THRIFT_BUILD_VERSION}/${archive})
    endif ()

    # A file already there with the right hash is not downloaded again.
    set(path ${SCOOF_ARROW_THIRDPARTY_DIR}/${archive})
    set(downloaded FALSE)
    foreach (url IN LISTS urls)
        file(DOWNLOAD ${url} ${path}
                EXPECTED_HASH SHA256=${ARROW_${name}_BUILD_SHA256_CHECKSUM}
                TLS_VERIFY ON
                STATUS status)
        list(GET status 0 code)
        if (code EQUAL 0)
            set(downloaded TRUE)
            break()
        endif ()
        list(GET status 1 reason)
        message(STATUS "Downloading ${archive} from ${url} failed: ${reason}")
        file(REMOVE ${path})
    endforeach ()
    if (NOT downloaded)
        message(FATAL_ERROR "Could not download ${archive}, which Arrow needs; it can be put in ${SCOOF_ARROW_THIRDPARTY_DIR} by hand")
    endif ()
    list(APPEND arrow_thirdparty_env ARROW_${name}_URL=${path})
endforeach ()

set(ARROW_INSTALL_DIR ${CMAKE_BINARY_DIR}/_deps/arrow-install)
set(ARROW_INCLUDE_DIR ${ARROW_INSTALL_DIR}/include)
set(ARROW_LIB_DIR ${ARROW_INSTALL_DIR}/lib)

if (MSVC)
    set(PARQUET_LIBRARY ${ARROW_LIB_DIR}/parquet_static.lib)
    set(ARROW_LIBRARY ${ARROW_LIB_DIR}/arrow_static.lib)
else ()
    set(PARQUET_LIBRARY ${ARROW_LIB_DIR}/libparquet.a)
    set(ARROW_LIBRARY ${ARROW_LIB_DIR}/libarrow.a)
endif ()
set(ARROW_BUNDLED_LIBRARY ${ARROW_LIB_DIR}/${CMAKE_STATIC_LIBRARY_PREFIX}arrow_bundled_dependencies${CMAKE_STATIC_LIBRARY_SUFFIX})

# The project is C++ alone, so it knows of a C compiler only when it is given one, as the
# gcc-* and clang-* presets do; else Arrow's C dependencies take the system's default.
set(arrow_c_compiler)
if (CMAKE_C_COMPILER)
    set(arrow_c_compiler -DCMAKE_C_COMPILER=${CMAKE_C_COMPILER})
endif ()

ExternalProject_Add(
        arrow_build
        SOURCE_DIR ${arrow_SOURCE_DIR}/cpp
        BINARY_DIR ${CMAKE_BINARY_DIR}/_deps/arrow-build
        INSTALL_DIR ${ARROW_INSTALL_DIR}
        DOWNLOAD_COMMAND ""
        UPDATE_COMMAND ""
        # Arrow reads the dependencies' URLs from its environment when it is configured.
        CMAKE_COMMAND ${CMAKE_COMMAND} -E env ${arrow_thirdparty_env} ${CMAKE_COMMAND}
        CMAKE_ARGS
            -DCMAKE_BUILD_TYPE=Release
            ${arrow_c_compiler}
            -DCMAKE_CXX_COMPILER=${CMAKE_CXX_COMPILER}
            -DCMAKE_INSTALL_PREFIX=<INSTALL_DIR>
            -DCMAKE_INSTALL_LIBDIR=lib
            -DARROW_BUILD_STATIC=ON
            -DARROW_BUILD_SHARED=OFF
            -DARROW_DEPENDENCY_SOURCE=BUNDLED
            -DARROW_DEPENDENCY_USE_SHARED=OFF
            -DARROW_PARQUET=ON
            -DARROW_WITH_SNAPPY=ON
            -DARROW_WITH_ZSTD=ON
            -DARROW_WITH_LZ4=ON
            -DARROW_WITH_ZLIB=ON
            # The sanitizers replace malloc, which an allocator of Arrow's own would bypass.
            -DARROW_MIMALLOC=OFF
            -DARROW_JEMALLOC=OFF
        BUILD_BYPRODUCTS ${PARQUET_LIBRARY} ${ARROW_LIBRARY} ${ARROW_BUNDLED_LIBRARY}
        # Its thousands of lines of output go to logs in arrow_build-prefix, and are shown only
        # if a step fails, so that they do not bury the project's own warnings.
        LOG_CONFIGURE TRUE
        LOG_BUILD TRUE
        LOG_INSTALL TRUE
        LOG_OUTPUT_ON_FAILURE TRUE
)

# The installed libraries, as targets: they exist only once arrow_build has run, so they are
# declared here rather than found, and every target linking them waits for it.
find_package(Threads REQUIRED)
file(MAKE_DIRECTORY ${ARROW_INCLUDE_DIR}) # imported targets' include directories must exist

add_library(arrow_bundled_dependencies STATIC IMPORTED GLOBAL)
set_target_properties(arrow_bundled_dependencies PROPERTIES IMPORTED_LOCATION ${ARROW_BUNDLED_LIBRARY})

add_library(Arrow::arrow STATIC IMPORTED GLOBAL)
set_target_properties(Arrow::arrow PROPERTIES IMPORTED_LOCATION ${ARROW_LIBRARY})
target_include_directories(Arrow::arrow SYSTEM INTERFACE ${ARROW_INCLUDE_DIR})
target_compile_definitions(Arrow::arrow INTERFACE ARROW_STATIC)
target_link_libraries(Arrow::arrow INTERFACE arrow_bundled_dependencies Threads::Threads ${CMAKE_DL_LIBS})
add_dependencies(Arrow::arrow arrow_build)

add_library(Parquet::parquet STATIC IMPORTED GLOBAL)
set_target_properties(Parquet::parquet PROPERTIES IMPORTED_LOCATION ${PARQUET_LIBRARY})
target_compile_definitions(Parquet::parquet INTERFACE PARQUET_STATIC)
target_link_libraries(Parquet::parquet INTERFACE Arrow::arrow)
add_dependencies(Parquet::parquet arrow_build)
