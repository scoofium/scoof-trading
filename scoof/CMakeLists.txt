# The trading robot: its strategies and how it runs, which know nothing of any venue, and, one
# target per venue, what it takes to trade on each; then the program, which links them all.

# The robot itself: its strategies, and running them live on a LiveNode, through a Venue.
file(GLOB_RECURSE ROBOT_HEADERS CONFIGURE_DEPENDS lib/robot/*.h lib/strategy/*.h)

add_library(scoof STATIC
        lib/robot/RobotOptions.cpp
        lib/robot/RobotRunner.cpp
        lib/strategy/EmaCross.cpp
)
target_sources(scoof PUBLIC
        FILE_SET HEADERS
        BASE_DIRS lib
        FILES ${ROBOT_HEADERS}
)
target_compile_features(scoof PUBLIC cxx_std_23)
target_include_directories(scoof PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/lib)
target_link_libraries(scoof PUBLIC adapter_common engine model)

strict_build_mode(scoof)

# Bybit, for the robot.
file(GLOB_RECURSE BYBIT_VENUE_HEADERS CONFIGURE_DEPENDS lib/venue/bybit/*.h)

add_library(scoof_bybit STATIC
        lib/venue/bybit/BybitVenue.cpp
)
target_sources(scoof_bybit PUBLIC
        FILE_SET HEADERS
        BASE_DIRS lib
        FILES ${BYBIT_VENUE_HEADERS}
)
target_compile_features(scoof_bybit PUBLIC cxx_std_23)
target_link_libraries(scoof_bybit PUBLIC scoof adapter_bybit)

strict_build_mode(scoof_bybit)

# OKX, for the robot.
file(GLOB_RECURSE OKX_VENUE_HEADERS CONFIGURE_DEPENDS lib/venue/okx/*.h)

add_library(scoof_okx STATIC
        lib/venue/okx/OkxVenue.cpp
)
target_sources(scoof_okx PUBLIC
        FILE_SET HEADERS
        BASE_DIRS lib
        FILES ${OKX_VENUE_HEADERS}
)
target_compile_features(scoof_okx PUBLIC cxx_std_23)
target_link_libraries(scoof_okx PUBLIC scoof adapter_okx)

strict_build_mode(scoof_okx)

# The program, with every venue, as the examples are: not in builds without them.
if (SCOOF_BUILD_EXAMPLES)
    add_executable(scoof_robot app/main.cpp)
    strict_build_mode(scoof_robot)
    target_link_libraries(scoof_robot PRIVATE scoof_bybit scoof_okx)
endif ()

if (BUILD_TESTING)
    add_subdirectory(tests)
endif ()
