# Binance's clients, of its USDⓈ-M futures.
add_venue_library(live_binance
        INCLUDE_ROOT ../..
        SOURCES
        BinanceExecutionClient.cpp
        details/OrderConverter.cpp
        LIBS live_common adapter_binance
)
