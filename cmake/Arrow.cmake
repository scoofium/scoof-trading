include(FetchContent)
include(ExternalProject)

# Apache Arrow's C++ libraries, for Parquet: only the Parquet reader and what it needs, as static
# libraries, with the compression codecs Parquet files are written with in practice.
#
# FetchContent only downloads the source: Arrow's build cannot be a subdirectory of another
# project's, as it finds its own scripts and modules from CMAKE_SOURCE_DIR. ExternalProject
# builds it as a project of its own instead, which keeps the build type's flags (sanitizers,
# coverage, -Werror) and LTO off its code too: it is built optimized, once per build tree, with
# the same compilers. Its own dependencies (Thrift and the codecs) it downloads and builds
# itself, at their versions and hashes pinned in its cpp/thirdparty/versions.txt, into one more
# static library, arrow_bundled_dependencies.
FetchContent_Declare(
        arrow
        URL https://github.com/apache/arrow/releases/download/apache-arrow-25.0.1/apache-arrow-25.0.1.tar.gz
        URL_HASH SHA256=43d5de0a581f43cf63a2c06b4dcf13b9ff6fcd800f023324596e5781093bc500
        # No CMakeLists.txt there, so FetchContent_MakeAvailable() downloads without adding it.
        SOURCE_SUBDIR download-only
)
FetchContent_MakeAvailable(arrow)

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

ExternalProject_Add(
        arrow_build
        SOURCE_DIR ${arrow_SOURCE_DIR}/cpp
        BINARY_DIR ${CMAKE_BINARY_DIR}/_deps/arrow-build
        INSTALL_DIR ${ARROW_INSTALL_DIR}
        DOWNLOAD_COMMAND ""
        UPDATE_COMMAND ""
        CMAKE_ARGS
            -DCMAKE_BUILD_TYPE=Release
            -DCMAKE_C_COMPILER=${CMAKE_C_COMPILER}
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
