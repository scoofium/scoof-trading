file(GLOB_RECURSE HEADERS CONFIGURE_DEPENDS lib/*.h)
# details/ directories hold what the library's own sources share, such as the simdjson readers:
# not part of its interface, so not among the headers it exports.
list(FILTER HEADERS EXCLUDE REGEX "/details/")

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

if (BUILD_TESTING)
    add_subdirectory(tests)
endif ()
if (SCOOF_BUILD_BENCHMARKS)
    add_subdirectory(bench)
endif ()
