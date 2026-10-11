file(GLOB_RECURSE HEADERS CONFIGURE_DEPENDS lib/*.h)
# details/ directories hold what the library's own sources share, such as the simdjson readers:
# not part of its interface, so not among the headers it exports.
list(FILTER HEADERS EXCLUDE REGEX "/details/")

# Parsers and request builders for exchange protocols, without any IO: bytes in, messages out,
# and messages in, bytes out. simdjson and BoringSSL stay private to the library.
add_library(protocol STATIC
        lib/details/Hmac.cpp
        lib/common/ParseBuffers.cpp
        lib/bybit/parser/WSParser.cpp
        lib/bybit/parser/RestParser.cpp
        lib/bybit/details/PublicReaders.cpp
        lib/bybit/details/PrivateReaders.cpp
        lib/bybit/details/RestReaders.cpp
        lib/bybit/Requests.cpp
        lib/bybit/trade/TradeRequests.cpp
        lib/okx/parser/WSParser.cpp
        lib/okx/parser/RestParser.cpp
        lib/okx/details/PublicReaders.cpp
        lib/okx/details/PrivateReaders.cpp
        lib/okx/Requests.cpp
        lib/okx/trade/TradeRequests.cpp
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
