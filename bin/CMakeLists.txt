add_library(tradebin STATIC
        command/DownloadData.cpp
        command/Command.h
        command/CLIParser.cpp
        command/CLIParser.h
        command/LogSettings.h
        command/LogSettings.cpp
        command/trade/Trading.h
        command/trade/Trading.cpp
        command/trade/Backtest.h
        command/trade/Backtest.cpp
        command/DownloadData.h
        command/trade/TradingBase.h
)

target_link_libraries(tradebin PUBLIC
        scoof_trading
        Boost::beast
        Boost::json
        Boost::program_options
        Boost::log
        Boost::log_setup
        OpenSSL::Crypto
        OpenSSL::SSL
)
target_include_directories(tradebin PRIVATE ${CMAKE_SOURCE_DIR}/bin)

set(LAUNCHER_NAME scoof)
add_executable(${LAUNCHER_NAME} main.cpp)
try_setup_coverage_options(${LAUNCHER_NAME})

target_include_directories(${LAUNCHER_NAME} PRIVATE ${CMAKE_SOURCE_DIR}/bin)
target_link_libraries(${LAUNCHER_NAME}      PRIVATE tradebin)
set_target_properties(${LAUNCHER_NAME}      PROPERTIES INSTALL_RPATH "$ORIGIN:$ORIGIN/../lib")

install(TARGETS ${LAUNCHER_NAME}
        LIBRARY DESTINATION lib64
        ARCHIVE DESTINATION lib
        RUNTIME DESTINATION bin
)