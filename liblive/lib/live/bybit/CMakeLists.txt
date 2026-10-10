# Bybit's clients.
add_venue_library(live_bybit
        INCLUDE_ROOT ../..
        SOURCES
        BybitExecutionClient.cpp
        details/OrderConverter.cpp
        LIBS live_common adapter_bybit
)
