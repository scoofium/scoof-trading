cmake_minimum_required(VERSION 3.28)
project(boost)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

include(cmake/OpenSSL.cmake)
include(cmake/Boost.cmake)
include(cmake/BuildType.cmake)
include(cmake/TA-Lib.cmake)

set(CMAKE_CXX_FLAGS_RELEASE "${CMAKE_CXX_FLAGS_RELEASE} -static-libgcc -static-libstdc++ -Wall -Wextra -Wpedantic -Werror -Wno-unused-parameter -Wno-unused-variable -Wno-dangling-reference")
set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELEASE ON)
set(CMAKE_CXX_FLAGS_DEBUG "${CMAKE_CXX_FLAGS_DEBUG}")

set(LAUNCHER_NAME scoof)
set(LIBRARY_NAME scoof_trading)

add_library(${LIBRARY_NAME} SHARED
        lib/net/HttpClient.h
        lib/net/HttpClient.cpp
        lib/net/WebSocketClient.cpp
        lib/net/WebSocketClient.h
        lib/connector/Credentials.h
        lib/connector/Credentials.cpp
        lib/connector/okx/OkxConnector.cpp
        lib/connector/okx/OkxConnector.h
        lib/connector/okx/OkxError.cpp
        lib/connector/okx/OkxError.h
        lib/connector/okx/OkxDataExtractor.cpp
        lib/connector/okx/OkxDataExtractor.h
        lib/connector/okx/OkxStockExchange.h
        lib/connector/okx/OkxStockExchange.cpp
        lib/algo/candle/OhlcvCsvFile.cpp
        lib/algo/candle/OhlcvCsvFile.h
        lib/algo/candle/Candles.cpp
        lib/algo/candle/Candles.h
        lib/algo/Instrument.h
        lib/algo/Instrument.cpp
        lib/algo/StockExchange.h
        lib/algo/StockMessages.h
        lib/algo/StockMessages.cpp
        lib/algo/strategy/Strategy.h
        lib/algo/strategy/PrimalStrategy.h
        lib/utils/Crypto.cpp
        lib/utils/Timestamp.cpp
        lib/utils/Timestamp.h
        lib/utils/Error.cpp
        lib/utils/Error.h
        lib/algo/indicators/Ma.h
        lib/algo/indicators/Rsi.h
        lib/algo/indicators/TechAnalysis.h
        lib/algo/indicators/PlusDI.h
        lib/algo/indicators/MinusDI.h
        lib/algo/Wallet.cpp
        lib/algo/Wallet.h
        lib/algo/Currency.cpp
        lib/algo/Currency.h
        lib/algo/backtest/BacktestExchange.h
        lib/algo/backtest/BacktestExchange.cpp
)
try_setup_coverage_options(${LIBRARY_NAME})

target_include_directories(${LIBRARY_NAME} PUBLIC lib)
target_link_libraries(${LIBRARY_NAME} PUBLIC
        Boost::log
        Boost::json
        Boost::beast
        OpenSSL::Crypto
        OpenSSL::SSL
        stdc++exp
)

add_executable(${LAUNCHER_NAME} main.cpp
        bin/command/DownloadData.cpp
        bin/command/Command.h
        bin/command/CLIParser.cpp
        bin/command/CLIParser.h
        bin/command/trade/Trading.h
        bin/command/trade/Trading.cpp
        bin/command/trade/Backtest.h
        bin/command/trade/Backtest.cpp
        bin/command/DownloadData.h
        bin/command/trade/TradingBase.h
)
try_setup_coverage_options(${LAUNCHER_NAME})

target_include_directories(${LIBRARY_NAME} PUBLIC bin)
target_link_libraries(${LAUNCHER_NAME} PRIVATE scoof_trading Boost::json Boost::program_options ta-lib-static)
set_target_properties(${LAUNCHER_NAME} PROPERTIES INSTALL_RPATH "$ORIGIN:$ORIGIN/../lib64")

enable_testing()
add_subdirectory(tests)

include(cmake/Install.cmake)