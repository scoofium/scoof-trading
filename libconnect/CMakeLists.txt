include(cmake/Boost)
include(cmake/BoringSSL)
include(cmake/CaBundle)

if (WIN32)
    # Target Windows 10+ for Asio, and allow std::getenv without MSVC CRT deprecation warnings.
    add_compile_definitions(_WIN32_WINNT=0x0A00 _CRT_SECURE_NO_WARNINGS)
endif ()

file(GLOB_RECURSE HEADERS CONFIGURE_DEPENDS lib/*.h)
ca_bundle_source(CA_BUNDLE_SOURCE lib/tls/NoCaBundle.cpp)

add_library(connect STATIC
        lib/io/IOContext.cpp
        lib/ws/WSError.cpp
        lib/ws/WSClient.cpp
        lib/ws/detail/FrameQueue.cpp
        lib/ws/detail/Outbox.cpp
        lib/ws/detail/Session.cpp
        lib/ws/detail/StagingQueue.cpp
        lib/tls/TlsContext.cpp
        lib/https/HttpsClient.cpp
        lib/https/HttpsError.cpp
        lib/https/HttpsResponse.cpp
        lib/https/detail/Session.cpp
        ${CA_BUNDLE_SOURCE}
        lib/ws/WSStage.h
        lib/ws/WSCloseInfo.h
        lib/ws/WSCallbacks.h
        lib/ws/WSEndpoint.h
        lib/ws/WSOptions.h
)

target_sources(connect PUBLIC
        FILE_SET HEADERS
        BASE_DIRS lib
        FILES ${HEADERS}
)
target_compile_features(connect PUBLIC cxx_std_23)
target_include_directories(connect PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/lib)
target_link_libraries(connect PRIVATE Boost::beast ssl crypto)

strict_build_mode(connect)

add_executable(ws_echo examples/ws_echo.cpp)
strict_build_mode(ws_echo)
target_link_libraries(ws_echo PRIVATE connect)

add_executable(https_get examples/https_get.cpp)
strict_build_mode(https_get)
target_link_libraries(https_get PRIVATE connect)

add_subdirectory(tests)

add_subdirectory(bench)
