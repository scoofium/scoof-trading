# Binance's USDⓈ-M futures API.
add_venue_library(adapter_binance
        INCLUDE_ROOT ../..
        SOURCES
        details/ExecutionConverter.cpp
        details/HistoryLoader.cpp
        details/InstrumentConverter.cpp
        details/MarketConverter.cpp
        execution/ExecutionTracker.cpp
        feed/MarketFeed.cpp
        feed/PrivateFeed.cpp
        feed/Streams.cpp
        instrument/InstrumentLoader.cpp
        instrument/Symbology.cpp
        protocol/Requests.cpp
        protocol/details/PrivateReaders.cpp
        protocol/details/PublicReaders.cpp
        protocol/details/RestReaders.cpp
        protocol/parser/RestParser.cpp
        protocol/parser/WSParser.cpp
        protocol/trade/TradeRequests.cpp
        rest/SignedRest.cpp
        LIBS adapter_common
        # Its parsers read JSON with simdjson, which stays out of its headers.
        PRIVATE_LIBS simdjson
)
