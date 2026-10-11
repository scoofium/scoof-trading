# Bybit's V5 API.
add_venue_library(adapter_bybit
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
        rest/SignedRest.cpp
        LIBS adapter_common
)
