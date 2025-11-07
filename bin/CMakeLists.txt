set(LAUNCHER_NAME scoof)

add_executable(${LAUNCHER_NAME} main.cpp
        command/DownloadData.cpp
        command/Command.h
        command/CLIParser.cpp
        command/CLIParser.h
        command/trade/Trading.h
        command/trade/Trading.cpp
        command/trade/Backtest.h
        command/trade/Backtest.cpp
        command/DownloadData.h
        command/trade/TradingBase.h
)
try_setup_coverage_options(${LAUNCHER_NAME})

target_include_directories(${LAUNCHER_NAME} PRIVATE ${CMAKE_SOURCE_DIR}/bin)
target_link_libraries(${LAUNCHER_NAME} PRIVATE
        scoof_trading
        Boost::beast
        Boost::json
        Boost::program_options
        Boost::log
        OpenSSL::Crypto
        OpenSSL::SSL
)
set_target_properties(${LAUNCHER_NAME} PROPERTIES INSTALL_RPATH "$ORIGIN:$ORIGIN/../lib")

install(TARGETS ${LAUNCHER_NAME}
        LIBRARY DESTINATION lib64
        ARCHIVE DESTINATION lib
        RUNTIME DESTINATION bin
)