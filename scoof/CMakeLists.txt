# The trading robot this repository ships: its strategies, and the two programs that run them,
# on librobot, which knows neither.

# The strategies, and the registry of them the programs offer. libprotocol for its decimal
# parsing, which reads the sizes asked for.
file(GLOB STRATEGY_HEADERS CONFIGURE_DEPENDS lib/scoof/strategy/*.h)

add_library(scoof STATIC
        lib/scoof/strategy/AbsorptionFollow.cpp
        lib/scoof/strategy/BuiltinStrategies.cpp
        lib/scoof/strategy/EmaCross.cpp
        lib/scoof/strategy/PositionHolder.cpp
)
target_sources(scoof PUBLIC
        FILE_SET HEADERS
        BASE_DIRS lib
        FILES ${STRATEGY_HEADERS}
)
target_compile_features(scoof PUBLIC cxx_std_23)
target_include_directories(scoof PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/lib)
target_link_libraries(scoof PUBLIC robot PRIVATE protocol)

strict_build_mode(scoof)

# The programs, as the examples are: not in builds without them. The live one links every
# venue, and robot_redis for --redis; the backtest only their adapters, for the loaders that
# read saved instrument lists.
if (SCOOF_BUILD_EXAMPLES)
    add_executable(scoof_robot app/main.cpp)
    strict_build_mode(scoof_robot)
    target_link_libraries(scoof_robot PRIVATE scoof robot_live robot_redis live_bybit live_okx)

    add_executable(scoof_backtest app/backtest_main.cpp)
    strict_build_mode(scoof_backtest)
    target_link_libraries(scoof_backtest PRIVATE scoof robot_backtest adapter_bybit adapter_okx)
endif ()

if (BUILD_TESTING)
    add_subdirectory(tests)
endif ()
