# The trading robot: its strategies and how it runs, which know nothing of any venue, reaching
# one only as liblive's Venue; then the program, which links the venues it offers.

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
target_link_libraries(scoof PUBLIC live_common engine model)

strict_build_mode(scoof)

# The program, with every venue, as the examples are: not in builds without them.
if (SCOOF_BUILD_EXAMPLES)
    add_executable(scoof_robot app/main.cpp)
    strict_build_mode(scoof_robot)
    target_link_libraries(scoof_robot PRIVATE scoof live_bybit live_okx)
endif ()

if (BUILD_TESTING)
    add_subdirectory(tests)
endif ()
