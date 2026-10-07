include(cmake/Boost)
include(cmake/BoringSSL)
include(cmake/CaBundle)

file(GLOB_RECURSE HEADERS CONFIGURE_DEPENDS lib/*.h)
ca_bundle_source(CA_BUNDLE_SOURCE lib/tls/NoCaBundle.cpp)

add_library(connect STATIC
        lib/tls/TlsCache.cpp
        lib/tls/TlsContext.cpp
        lib/ws/WSClient.cpp
        lib/ws/WSConnection.cpp
        lib/ws/WSError.cpp
        lib/ws/detail/FrameQueue.cpp
        lib/ws/detail/Outbox.cpp
        lib/ws/detail/Session.cpp
        lib/ws/detail/StagingQueue.cpp
        lib/https/HttpsClient.cpp
        lib/https/HttpsConnection.cpp
        lib/https/HttpsError.cpp
        lib/https/HttpsResponse.cpp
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

add_executable(ws_echo examples/ws_echo.cpp)
strict_build_mode(ws_echo)
target_link_libraries(ws_echo PRIVATE connect)

add_executable(https_get examples/https_get.cpp)
strict_build_mode(https_get)
target_link_libraries(https_get PRIVATE connect)

if (BUILD_TESTING)
    add_subdirectory(tests)
endif ()

add_subdirectory(bench)
