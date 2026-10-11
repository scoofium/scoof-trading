include(CaBundle)

file(GLOB_RECURSE HEADERS CONFIGURE_DEPENDS lib/*.h)
ca_bundle_source(CA_BUNDLE_SOURCE lib/tls/NoCaBundle.cpp)

add_library(connect STATIC
        lib/tls/TlsCache.cpp
        lib/tls/TlsContext.cpp
        lib/ws/WSClient.cpp
        lib/ws/WSConnection.cpp
        lib/ws/error/WSError.cpp
        lib/ws/detail/FrameQueue.cpp
        lib/ws/detail/Outbox.cpp
        lib/ws/detail/Session.cpp
        lib/ws/detail/StagingQueue.cpp
        lib/https/HttpsClient.cpp
        lib/https/HttpsConnection.cpp
        lib/https/error/HttpsError.cpp
        lib/https/message/HttpsResponse.cpp
        lib/https/detail/Session.cpp
        ${CA_BUNDLE_SOURCE}
)

target_sources(connect PUBLIC
        FILE_SET HEADERS
        BASE_DIRS lib
        FILES ${HEADERS}
)
target_compile_features(connect PUBLIC cxx_std_23)
target_include_directories(connect PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/lib)
target_link_libraries(connect PUBLIC io PRIVATE Boost::beast ssl crypto)
if (WIN32)
    # TlsContext reads the CA locations from the environment with std::getenv, which the CRT
    # deprecates.
    target_compile_definitions(connect PRIVATE _CRT_SECURE_NO_WARNINGS)
endif ()

strict_build_mode(connect)

# What tests and benchmarks of libconnect and of the libraries built on it share: a localhost
# certificate, TLS helpers, and a WebSocket server on the loopback addresses.
add_library(connect_test_support INTERFACE)
target_include_directories(connect_test_support INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/tests/support)
target_link_libraries(connect_test_support INTERFACE connect Boost::beast ssl crypto)
if (WIN32)
    # ScopedEnv uses std::getenv, which the CRT deprecates.
    target_compile_definitions(connect_test_support INTERFACE _CRT_SECURE_NO_WARNINGS)
endif ()

if (SCOOF_BUILD_EXAMPLES)
    add_subdirectory(examples)
endif ()
if (BUILD_TESTING)
    add_subdirectory(tests)
endif ()

if (SCOOF_BUILD_BENCHMARKS)
    add_subdirectory(bench)
endif ()
