# Apache Arrow's C++ libraries, for Parquet: the Parquet reader and what it needs, as static
# libraries, with the compression codecs Parquet files are written with in practice. In four
# steps:
#
#   1. Download Arrow's source (FetchContent, without adding it to this build).
#   2. Download the archives of Arrow's own dependencies, at the versions Arrow pins.
#   3. Build and install Arrow as a project of its own (ExternalProject), from those archives.
#   4. Declare its installed libraries as the imported targets Arrow::arrow and Parquet::parquet.
#
# Arrow's build cannot be a subdirectory of another project's: it finds its own scripts and
# modules from CMAKE_SOURCE_DIR. Built apart, it also keeps this build type's flags (sanitizers,
# coverage, -Werror) and LTO off its code: it is built optimized, once per build tree, with the
# same compilers (with MSVC, as Debug for a Debug build; with Clang on Windows, as clang-cl; see
# step 3).

include(FetchContent)
include(ExternalProject)

# ------------------------------------------------------------------------------------------------
# 1. Arrow's source.

FetchContent_Declare(
        arrow
        URL https://github.com/apache/arrow/releases/download/apache-arrow-25.0.1/apache-arrow-25.0.1.tar.gz
        URL_HASH SHA256=43d5de0a581f43cf63a2c06b4dcf13b9ff6fcd800f023324596e5781093bc500
        # No CMakeLists.txt there, so FetchContent_MakeAvailable() downloads without adding it.
        SOURCE_SUBDIR download-only
)
FetchContent_MakeAvailable(arrow)

# ------------------------------------------------------------------------------------------------
# 2. Arrow's own dependencies.
#
# Arrow's build would download them itself, but there a failed download fails the build minutes
# in, and Thrift's comes through a redirect to whichever Apache mirror answers. They are
# downloaded here instead, at configure time, as every other dependency is, at the versions,
# hashes and URLs Arrow pins in its cpp/thirdparty/versions.txt, so they follow it when it is
# updated. Arrow's build then takes each from the file its ARROW_<NAME>_URL environment variable
# names, and checks its hash again.

set(SCOOF_ARROW_THIRDPARTY_DIR ${CMAKE_BINARY_DIR}/_deps/arrow-thirdparty CACHE PATH
        "Where the archives of Arrow's own dependencies are downloaded to; one directory for every build tree shares them")

# The dependencies a Parquet reader with the codecs of step 3 needs: Boost for Thrift, and the
# RapidJSON and xsimd headers. An Arrow component turned on there that needs more downloads it
# from its build, as before.
set(ARROW_THIRDPARTY BOOST LZ4 RAPIDJSON SNAPPY THRIFT XSIMD ZLIB ZSTD)

# Downloads `url`, or the next of `ARGN` if it fails, to `path`, which must have `sha256`. A file
# already there with that hash is not downloaded again.
#
# The hash is checked here rather than by file(DOWNLOAD)'s EXPECTED_HASH, for which another one is
# an error that fails the configuration even when the next URL would do: a site that is gone often
# answers with a page of its own instead of failing.
function(arrow_download path sha256 url)
    if (EXISTS ${path})
        file(SHA256 ${path} actual)
        if (actual STREQUAL "${sha256}")
            return()
        endif ()
    endif ()
    foreach (candidate IN ITEMS ${url} ${ARGN})
        file(DOWNLOAD ${candidate} ${path} TLS_VERIFY ON STATUS status)
        list(GET status 0 code)
        list(GET status 1 reason)
        if (code EQUAL 0)
            file(SHA256 ${path} actual)
            if (actual STREQUAL "${sha256}")
                return()
            endif ()
            set(reason "its SHA256 is ${actual}, not ${sha256}")
        endif ()
        message(STATUS "Downloading ${candidate} failed: ${reason}")
        file(REMOVE ${path})
    endforeach ()
    message(FATAL_ERROR "Could not download ${path}, which Arrow needs; it can be put there by hand")
endfunction()

# Downloads each of ARROW_THIRDPARTY into SCOOF_ARROW_THIRDPARTY_DIR, and sets `out_env` to the
# NAME=VALUE pairs that point Arrow's build at them.
#
# versions.txt is a shell script. Its lines read here are of two kinds:
#   ARROW_THRIFT_BUILD_VERSION=0.22.0
#   ARROW_THRIFT_BUILD_SHA256_CHECKSUM=794a...
#   "ARROW_THRIFT_URL thrift-${ARROW_THRIFT_BUILD_VERSION}.tar.gz https://.../thrift-...tar.gz"
# The second kind names the archive and its URL in the shell's ${...}, which string(CONFIGURE)
# expands the same, once the first kind's variables are set.
function(arrow_download_thirdparty out_env)
    file(STRINGS ${arrow_SOURCE_DIR}/cpp/thirdparty/versions.txt lines)
    foreach (line IN LISTS lines)
        if (line MATCHES "^(ARROW_[A-Z0-9_]+_BUILD_(VERSION|SHA256_CHECKSUM))=(.+)$")
            set(${CMAKE_MATCH_1} ${CMAKE_MATCH_3})
        endif ()
    endforeach ()

    set(env)
    foreach (name IN LISTS ARROW_THIRDPARTY)
        set(archive)
        foreach (line IN LISTS lines)
            if (line MATCHES "^ *\"ARROW_${name}_URL ([^ ]+) ([^\"]+)\"")
                string(CONFIGURE ${CMAKE_MATCH_1} archive)
                string(CONFIGURE ${CMAKE_MATCH_2} url)
                break()
            endif ()
        endforeach ()
        set(sha256 ${ARROW_${name}_BUILD_SHA256_CHECKSUM})
        if (NOT archive OR NOT sha256)
            message(FATAL_ERROR "Arrow's versions.txt has no URL or SHA256 for ${name}")
        endif ()

        set(fallbacks)
        if (name STREQUAL "THRIFT")
            # Apache's archive keeps every release, after the mirrors have dropped it.
            set(fallbacks https://archive.apache.org/dist/thrift/${ARROW_THRIFT_BUILD_VERSION}/${archive})
        elseif (name STREQUAL "ZLIB")
            # zlib.net has been suspended by its host; zlib's author releases the same archive here.
            set(fallbacks https://github.com/madler/zlib/releases/download/v${ARROW_ZLIB_BUILD_VERSION}/${archive})
        endif ()

        set(path ${SCOOF_ARROW_THIRDPARTY_DIR}/${archive})
        arrow_download(${path} ${sha256} ${url} ${fallbacks})
        list(APPEND env ARROW_${name}_URL=${path})
    endforeach ()
    set(${out_env} ${env} PARENT_SCOPE)
endfunction()

arrow_download_thirdparty(ARROW_THIRDPARTY_ENV)

# ------------------------------------------------------------------------------------------------
# 3. Arrow's build, installed into the build tree.

set(ARROW_INSTALL_DIR ${CMAKE_BINARY_DIR}/_deps/arrow-install)
set(ARROW_INCLUDE_DIR ${ARROW_INSTALL_DIR}/include)
set(ARROW_LIB_DIR ${ARROW_INSTALL_DIR}/lib)

# The compilers Arrow is built with: this build's, except Clang with its GCC-style driver on
# Windows. Arrow and its dependencies build on Windows only with MSVC's command line, so they get
# clang-cl, the same Clang with that command line, beside it: what it builds links the same C
# runtime, and the same way. With either, Arrow is built as with MSVC, ARROW_MSVC.
#
# Arrow builds for SSE4.2 with MSVC's /arch:SSE4.2, which clang-cl does not take to enable the
# instructions as MSVC does: it needs Clang's own flag for them, else xsimd's intrinsics, which
# Arrow uses, do not compile.
set(ARROW_CXX_COMPILER ${CMAKE_CXX_COMPILER})
set(ARROW_C_COMPILER ${CMAKE_C_COMPILER})
set(ARROW_MSVC ${MSVC})
set(ARROW_CLANG_CL_ARGS)
if (CMAKE_CXX_COMPILER_ID STREQUAL "Clang" AND CMAKE_CXX_SIMULATE_ID STREQUAL "MSVC")
    if (CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "GNU")
        cmake_path(GET CMAKE_CXX_COMPILER PARENT_PATH clang_dir)
        find_program(SCOOF_ARROW_CLANG_CL clang-cl HINTS ${clang_dir} NO_DEFAULT_PATH REQUIRED)
        set(ARROW_CXX_COMPILER ${SCOOF_ARROW_CLANG_CL})
        set(ARROW_C_COMPILER ${SCOOF_ARROW_CLANG_CL})
        set(ARROW_MSVC TRUE)
    endif ()
    # Arrow merges its dependencies into one library with MSVC's lib.exe, which it looks for
    # beside the compiler, and finds there only from a Visual Studio developer prompt, which a
    # Clang build does not need: llvm-lib, beside clang-cl, does the same.
    cmake_path(GET CMAKE_CXX_COMPILER PARENT_PATH clang_dir)
    find_program(SCOOF_ARROW_LLVM_LIB llvm-lib HINTS ${clang_dir} NO_DEFAULT_PATH REQUIRED)
    set(ARROW_CLANG_CL_ARGS -DARROW_CXXFLAGS=-msse4.2 -DCMAKE_LIBTOOL=${SCOOF_ARROW_LLVM_LIB})
endif ()

# What it installs, which the build of every target linking it waits for. Arrow's own
# dependencies end up in one more static library of their own, arrow_bundled_dependencies.
if (ARROW_MSVC)
    set(PARQUET_LIBRARY ${ARROW_LIB_DIR}/parquet_static.lib)
    set(ARROW_LIBRARY ${ARROW_LIB_DIR}/arrow_static.lib)
else ()
    set(PARQUET_LIBRARY ${ARROW_LIB_DIR}/libparquet.a)
    set(ARROW_LIBRARY ${ARROW_LIB_DIR}/libarrow.a)
endif ()
set(ARROW_BUNDLED_LIBRARY ${ARROW_LIB_DIR}/${CMAKE_STATIC_LIBRARY_PREFIX}arrow_bundled_dependencies${CMAKE_STATIC_LIBRARY_SUFFIX})

# Release, whatever this build's type, except with MSVC's C runtime: there a Debug build links
# the debug one (/MDd) and checks its iterators, and the linker refuses to mix code built so with
# code that is not. So there, the build types made of Debug's flags take a Debug Arrow. The
# sanitizers' are not among them: MSVC's AddressSanitizer would need Arrow built with it.
set(ARROW_BUILD_TYPE Release)
if (ARROW_MSVC AND CMAKE_BUILD_TYPE MATCHES "^(Debug|Coverage)$")
    set(ARROW_BUILD_TYPE Debug)
endif ()

# The project is C++ alone, so it knows of a C compiler only when it is given one, as the gcc-*
# and clang-* presets do; else Arrow's C dependencies take the system's default.
set(ARROW_C_COMPILER_ARG)
if (ARROW_C_COMPILER)
    set(ARROW_C_COMPILER_ARG -DCMAKE_C_COMPILER=${ARROW_C_COMPILER})
endif ()

# Arrow's build, and those of its dependencies within it, each keep in their caches the tools
# they found themselves by path, such as MSVC's linker and lib.exe, and never look for them
# again: after the toolset is updated, they would go on with tools the update removed, the
# compiler alone given anew. So a build of other tools than those it was made with starts over,
# its configure step's stamps with it, so that it is configured again whatever else changed.
set(ARROW_BINARY_DIR ${CMAKE_BINARY_DIR}/_deps/arrow-build)
set(ARROW_TOOLCHAIN_FILE ${CMAKE_BINARY_DIR}/_deps/arrow-toolchain.txt)
# One line, as file(WRITE) ends lines with CRLF on Windows, which file(READ) gives back.
set(ARROW_TOOLCHAIN "${ARROW_C_COMPILER}|${ARROW_CXX_COMPILER}|${CMAKE_CXX_COMPILER_VERSION}|${CMAKE_LINKER}|${CMAKE_AR}")
set(arrow_built_with)
if (EXISTS ${ARROW_TOOLCHAIN_FILE})
    file(READ ${ARROW_TOOLCHAIN_FILE} arrow_built_with)
endif ()
if (NOT arrow_built_with STREQUAL ARROW_TOOLCHAIN)
    if (EXISTS ${ARROW_BINARY_DIR})
        message(STATUS "Arrow: the toolchain changed, so it is built again from the start")
    endif ()
    file(REMOVE_RECURSE ${ARROW_BINARY_DIR} ${CMAKE_BINARY_DIR}/arrow_build-prefix)
    file(WRITE ${ARROW_TOOLCHAIN_FILE} "${ARROW_TOOLCHAIN}")
endif ()

ExternalProject_Add(
        arrow_build
        SOURCE_DIR ${arrow_SOURCE_DIR}/cpp
        BINARY_DIR ${ARROW_BINARY_DIR}
        INSTALL_DIR ${ARROW_INSTALL_DIR}
        DOWNLOAD_COMMAND "" # step 1 did
        UPDATE_COMMAND ""
        # Arrow reads its dependencies' URLs (step 2) from its environment when it is configured.
        CMAKE_COMMAND ${CMAKE_COMMAND} -E env ${ARROW_THIRDPARTY_ENV} ${CMAKE_COMMAND}
        CMAKE_ARGS
            -DCMAKE_BUILD_TYPE=${ARROW_BUILD_TYPE}
            ${ARROW_C_COMPILER_ARG}
            -DCMAKE_CXX_COMPILER=${ARROW_CXX_COMPILER}
            ${ARROW_CLANG_CL_ARGS}
            -DCMAKE_INSTALL_PREFIX=<INSTALL_DIR>
            -DCMAKE_INSTALL_LIBDIR=lib
            # Its warnings never stop the build, as a dependency's are not the project's to
            # fix: Arrow makes them errors in a Debug build, and clang-cl warns of the
            # /arch:SSE4.2 Arrow gives it, which it does not take.
            -DBUILD_WARNING_LEVEL=PRODUCTION
            # Static libraries only, with every dependency built in rather than found.
            -DARROW_BUILD_STATIC=ON
            -DARROW_BUILD_SHARED=OFF
            -DARROW_DEPENDENCY_SOURCE=BUNDLED
            -DARROW_DEPENDENCY_USE_SHARED=OFF
            # Parquet, and the codecs its files are compressed with.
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

# ------------------------------------------------------------------------------------------------
# 4. The installed libraries, as targets.
#
# They exist only once arrow_build has run, so they are declared here rather than found with
# find_package(), and depend on arrow_build so that every target linking them waits for it.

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
