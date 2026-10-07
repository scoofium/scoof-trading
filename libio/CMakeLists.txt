include(cmake/Boost)

# The event loop and its timers (Asio's io_context), which libconnect's clients and anything
# else asynchronous run on. detail/ holds what the libraries built on it reach into, such as the
# io_context itself, so it is not among the headers it exports.
file(GLOB_RECURSE HEADERS CONFIGURE_DEPENDS lib/*.h)
list(FILTER HEADERS EXCLUDE REGEX "/detail/")

add_library(io STATIC
        lib/io/IOContext.cpp
        lib/io/SignalWatch.cpp
        lib/io/Timer.cpp
)
target_sources(io PUBLIC
        FILE_SET HEADERS
        BASE_DIRS lib
        FILES ${HEADERS}
)
target_compile_features(io PUBLIC cxx_std_23)
target_include_directories(io PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/lib)
target_link_libraries(io PRIVATE Boost::asio)
if (WIN32)
    # Target Windows 10+ for Asio: public, as all that includes Asio must agree on it.
    target_compile_definitions(io PUBLIC _WIN32_WINNT=0x0A00)
endif ()

strict_build_mode(io)

if (BUILD_TESTING)
    add_subdirectory(tests)
endif ()
