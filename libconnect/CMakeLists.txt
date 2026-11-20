# The event loop and its timers (io/, over Asio's io_context), which every client here and anything
# else asynchronous runs on, kept behind types of its own so that Asio stays out of the headers of
# what uses it; and on it, the TLS, WebSocket and HTTPS clients, the client of InfluxDB Line
# Protocol that writes to QuestDB (ilp/), and the Redis client below.
include(CaBundle)

file(GLOB_RECURSE HEADERS CONFIGURE_DEPENDS lib/*.h)
# The Redis client's headers are connect_redis's, below.
list(FILTER HEADERS EXCLUDE REGEX "/lib/connect/redis/")
ca_bundle_source(CA_BUNDLE_SOURCE lib/connect/tls/NoCaBundle.cpp)

add_library(connect STATIC
        lib/connect/io/IOContext.cpp
        lib/connect/io/SignalWatch.cpp
        lib/connect/io/Timer.cpp
        lib/connect/tls/TlsCache.cpp
        lib/connect/tls/TlsContext.cpp
        lib/connect/ws/WSClient.cpp
        lib/connect/ws/WSConnection.cpp
        lib/connect/ws/error/WSError.cpp
        lib/connect/ws/details/FrameQueue.cpp
        lib/connect/ws/details/Outbox.cpp
        lib/connect/ws/details/Session.cpp
        lib/connect/ws/details/StagingQueue.cpp
        lib/connect/https/HttpsClient.cpp
        lib/connect/https/HttpsConnection.cpp
        lib/connect/https/error/HttpsError.cpp
        lib/connect/https/message/HttpsResponse.cpp
        lib/connect/https/details/Session.cpp
        lib/connect/ilp/IlpAuthorization.cpp
        lib/connect/ilp/IlpBuffer.cpp
        lib/connect/ilp/IlpClient.cpp
        lib/connect/ilp/error/IlpErrc.cpp
        lib/connect/ilp/details/Sender.cpp
        lib/connect/ilp/details/ServerReplies.cpp
        ${CA_BUNDLE_SOURCE}
)

target_sources(connect PUBLIC
        FILE_SET HEADERS
        BASE_DIRS lib
        FILES ${HEADERS}
)
target_compile_features(connect PUBLIC cxx_std_23)
target_include_directories(connect PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/lib)
# simdjson reads QuestDB's answers, and stays out of the headers.
target_link_libraries(connect PRIVATE Boost::asio Boost::beast ssl crypto simdjson)
if (WIN32)
    # Target Windows 10+ for Asio: public, as all that includes Asio must agree on it.
    target_compile_definitions(connect PUBLIC _WIN32_WINNT=0x0A00)
endif ()

strict_build_mode(connect)

# The Redis client, a library of its own, so that a program without one neither builds nor
# links Boost.Redis; with publish/, the queue a dashboard's publisher sends through.
file(GLOB_RECURSE REDIS_HEADERS CONFIGURE_DEPENDS lib/connect/redis/*.h)

add_library(connect_redis STATIC
        lib/connect/redis/RedisClient.cpp
        lib/connect/redis/error/RedisError.cpp
        lib/connect/redis/message/RedisReplies.cpp
        lib/connect/redis/message/RedisReply.cpp
        lib/connect/redis/publish/RedisPublishQueue.cpp
        lib/connect/redis/stream/RedisStreamEntry.cpp
        lib/connect/redis/stream/RedisStreamReader.cpp
        lib/connect/redis/stream/RedisStreams.cpp
        lib/connect/redis/details/BoostRedis.cpp
        lib/connect/redis/details/RedisTls.cpp
        lib/connect/redis/details/Session.cpp
)

target_sources(connect_redis PUBLIC
        FILE_SET HEADERS
        BASE_DIRS lib
        FILES ${REDIS_HEADERS}
)
target_compile_features(connect_redis PUBLIC cxx_std_23)
# liboutput's Reporter is what a RedisPublishQueue tells of failures through.
target_link_libraries(connect_redis PUBLIC connect output PRIVATE Boost::redis Boost::beast ssl crypto)

strict_build_mode(connect_redis)

# What tests and benchmarks of libconnect and of the libraries built on it share: a localhost
# certificate, TLS helpers, and WebSocket, plain HTTP and Redis servers on the loopback addresses.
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
