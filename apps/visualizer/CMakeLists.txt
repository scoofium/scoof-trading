# The viewer: the bars the downloader fetched, of an instrument chosen among them, as candles in a
# window. The library is what it shows, knowing no venue, as it reads files only; the program opens
# the window.
file(GLOB VISUALIZER_HEADERS CONFIGURE_DEPENDS lib/visualizer/*.h)

add_library(visualizer STATIC
        lib/visualizer/BarCandles.cpp
        lib/visualizer/BarSource.cpp
        lib/visualizer/ChartSession.cpp
        lib/visualizer/LayoutFile.cpp
        lib/visualizer/Viewer.cpp
        lib/visualizer/VisualizerOptions.cpp
)
target_sources(visualizer PUBLIC
        FILE_SET HEADERS
        BASE_DIRS lib
        FILES ${VISUALIZER_HEADERS}
)
target_compile_features(visualizer PUBLIC cxx_std_23)
target_include_directories(visualizer PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/lib)
# store for reading the bars, ui for showing them.
target_link_libraries(visualizer PUBLIC model store ui)

strict_build_mode(visualizer)

# The program, as the examples are: not in builds without them.
if (SCOOF_BUILD_EXAMPLES)
    add_executable(scoof_visualizer app/main.cpp)
    strict_build_mode(scoof_visualizer)
    target_link_libraries(scoof_visualizer PRIVATE visualizer)
endif ()

if (BUILD_TESTING)
    add_subdirectory(tests)
endif ()
