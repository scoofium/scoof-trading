# What the programs under apps/ share of being command line programs: their options read alike
# (ArgScanner, OptionValues.h, OptionError), their logs written alike (Log, console_log()),
# the venues they can be told, and the environment. Nothing of any venue's, the model's or
# Arrow's, so that a program that links it links nothing more.
file(GLOB CLI_HEADERS CONFIGURE_DEPENDS lib/cli/*.h)

add_library(cli STATIC
        lib/cli/ConsoleLog.cpp
        lib/cli/Environment.cpp
)
target_sources(cli PUBLIC
        FILE_SET HEADERS
        BASE_DIRS lib
        FILES ${CLI_HEADERS}
)
target_compile_features(cli PUBLIC cxx_std_23)
target_include_directories(cli PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/lib)
target_link_libraries(cli PUBLIC tools)

strict_build_mode(cli)

if (BUILD_TESTING)
    add_subdirectory(tests)
endif ()
