# OKX's clients.
add_venue_library(live_okx
        INCLUDE_ROOT ../..
        SOURCES
        OkxExecutionClient.cpp
        details/OrderConverter.cpp
        LIBS live_common adapter_okx
)
