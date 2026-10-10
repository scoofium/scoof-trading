# Bybit's V5 API.
add_venue_library(adapter_bybit
        INCLUDE_ROOT ..
        SOURCES
        ExecutionTracker.cpp
        InstrumentLoader.cpp
        MarketFeed.cpp
        PrivateFeed.cpp
        SignedRest.cpp
        Streams.cpp
        Symbology.cpp
        details/ExecutionConverter.cpp
        details/HistoryLoader.cpp
        details/InstrumentConverter.cpp
        details/MarketConverter.cpp
        LIBS adapter_common
)
