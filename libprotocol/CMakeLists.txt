file(GLOB_RECURSE HEADERS CONFIGURE_DEPENDS lib/*.h)
# details/ directories hold what the library's own sources share, such as the simdjson readers:
# not part of its interface, so not among the headers it exports.
list(FILTER HEADERS EXCLUDE REGEX "/details/")
# The Redis codec's headers are protocol_redis's, below.
list(FILTER HEADERS EXCLUDE REGEX "/lib/protocol/redis/")

# Parsers and request builders for exchange protocols, without any IO: bytes in, messages out,
# and messages in, bytes out. simdjson and BoringSSL stay private to the library.
add_library(protocol STATIC
        lib/protocol/details/Hmac.cpp
        lib/protocol/common/ParseBuffers.cpp
        lib/protocol/bybit/parser/WSParser.cpp
        lib/protocol/bybit/parser/RestParser.cpp
        lib/protocol/bybit/details/PublicReaders.cpp
        lib/protocol/bybit/details/PrivateReaders.cpp
        lib/protocol/bybit/details/RestReaders.cpp
        lib/protocol/bybit/Requests.cpp
        lib/protocol/bybit/trade/TradeRequests.cpp
        lib/protocol/okx/parser/WSParser.cpp
        lib/protocol/okx/parser/RestParser.cpp
        lib/protocol/okx/details/PublicReaders.cpp
        lib/protocol/okx/details/PrivateReaders.cpp
        lib/protocol/okx/Requests.cpp
        lib/protocol/okx/trade/TradeRequests.cpp
)

target_sources(protocol PUBLIC
        FILE_SET HEADERS
        BASE_DIRS lib
        FILES ${HEADERS}
)
target_compile_features(protocol PUBLIC cxx_std_23)
target_include_directories(protocol PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/lib)
target_link_libraries(protocol PUBLIC tools PRIVATE simdjson crypto)

strict_build_mode(protocol)

# The model's market data as the fields of Redis stream entries, and back: a target of its own,
# as it is the one part of the library made of the model's types, which the venues' parsers
# leave to the adapters. Its details/ are exported, as its decoders are templates over whatever
# holds an entry's fields and use them.
file(GLOB_RECURSE REDIS_HEADERS CONFIGURE_DEPENDS lib/protocol/redis/*.h)

add_library(protocol_redis STATIC
        lib/protocol/redis/Decoders.cpp
        lib/protocol/redis/Encoders.cpp
)
target_sources(protocol_redis PUBLIC
        FILE_SET HEADERS
        BASE_DIRS lib
        FILES ${REDIS_HEADERS}
)
target_compile_features(protocol_redis PUBLIC cxx_std_23)
target_link_libraries(protocol_redis PUBLIC protocol model)

strict_build_mode(protocol_redis)

if (BUILD_TESTING)
    add_subdirectory(tests)
endif ()
if (SCOOF_BUILD_BENCHMARKS)
    add_subdirectory(bench)
endif ()
