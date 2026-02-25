set(LIBRARY_NAME scoof_trading)

set(HEADER_FILES
        net/HttpClient.h
        net/WebSocketClient.h
        connector/Credentials.h
        connector/bybit/BybitConnector.h
        connector/bybit/BybitError.h
        connector/bybit/BybitDataExtractor.h
        connector/bybit/BybitStockExchange.h
        algo/candle/OhlcvCsvFile.h
        algo/candle/Candles.h
        algo/Instrument.h
        algo/StockExchange.h
        algo/StockMessages.h
        algo/strategy/Strategy.h
        algo/strategy/PrimalStrategy.h
        utils/Timestamp.h
        utils/Error.h
        algo/indicators/Ma.h
        algo/indicators/ADX.h
        algo/indicators/Rsi.h
        algo/indicators/TechAnalysis.h
        algo/indicators/PlusDI.h
        algo/indicators/MinusDI.h
        algo/indicators/Indicator.h
        algo/Wallet.h
        algo/Currency.h
        algo/backtest/BacktestExchange.h
)

set(SOURCE_FILES
        net/HttpClient.cpp
        net/WebSocketClient.cpp
        connector/Credentials.cpp
        connector/bybit/BybitConnector.cpp
        connector/bybit/BybitError.cpp
        connector/bybit/BybitDataExtractor.cpp
        connector/bybit/BybitStockExchange.cpp
        algo/candle/OhlcvCsvFile.cpp
        algo/candle/Candles.cpp
        algo/Instrument.cpp
        algo/StockMessages.cpp
        utils/Crypto.cpp
        utils/Timestamp.cpp
        utils/Error.cpp
        algo/Wallet.cpp
        algo/Currency.cpp
        algo/backtest/BacktestExchange.cpp
        algo/indicators/ADX.cpp
        algo/indicators/MA.cpp
        algo/indicators/MinusDI.cpp
        algo/indicators/PlusDI.cpp
        algo/indicators/Rsi.cpp
        algo/indicators/TechAnalysis.cpp
        utils/Amount.h
        connector/bybit/BybitEncryption.h
)

add_library(${LIBRARY_NAME} SHARED ${HEADER_FILES} ${SOURCE_FILES})

try_setup_coverage_options(${LIBRARY_NAME})

target_include_directories(${LIBRARY_NAME} PUBLIC ${CMAKE_SOURCE_DIR}/lib)
target_link_libraries(${LIBRARY_NAME} PUBLIC
        Boost::log
        Boost::json
        Boost::beast
        OpenSSL::Crypto
        OpenSSL::SSL
        ta-lib-static
        stdc++exp
)

target_sources(${LIBRARY_NAME} PRIVATE ${SOURCE_FILES})

add_library(Scoof::scoof STATIC IMPORTED GLOBAL)
set_property(TARGET Scoof::scoof PROPERTY IMPORTED_LOCATION ${CMAKE_BINARY_DIR}/lib/lib${LIBRARY_NAME}.so)
set_property(TARGET Scoof::scoof PROPERTY INTERFACE_INCLUDE_DIRECTORIES ${CMAKE_SOURCE_DIR}/lib)
add_dependencies(Scoof::scoof ${LIBRARY_NAME})


install(TARGETS ${LIBRARY_NAME}
        LIBRARY DESTINATION lib
        ARCHIVE DESTINATION lib
        RUNTIME DESTINATION bin
)