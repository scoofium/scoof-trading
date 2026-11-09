# The viewer's primitives over Dear ImGui and ImPlot: a window to draw frames in, layouts,
# widgets, and charts of plain columns of numbers, knowing nothing of the model, so that what
# they show is a program's to say. All of ImGui, ImPlot, GLFW and OpenGL stay behind it: its
# headers are of its own types, so that a program draws with libui alone, and libui is free to
# change what it draws with.
file(GLOB_RECURSE HEADERS CONFIGURE_DEPENDS lib/*.h)
list(FILTER HEADERS EXCLUDE REGEX "/details/")

add_library(ui STATIC
        lib/ui/app/RequestFrame.cpp
        lib/ui/app/UiContext.cpp
        lib/ui/app/Window.cpp
        lib/ui/layout/Dockspace.cpp
        lib/ui/layout/SideDock.cpp
        lib/ui/layout/StatusBar.cpp
        lib/ui/plot/candle/CandleChart.cpp
        lib/ui/plot/candle/CandleColumns.cpp
        lib/ui/plot/candle/CandleLevels.cpp
        lib/ui/plot/time/TimeAxis.cpp
        lib/ui/plot/time/TimeTicks.cpp
        lib/ui/widget/Controls.cpp
        lib/ui/widget/IdScope.cpp
        lib/ui/widget/Panel.cpp
        lib/ui/widget/Table.cpp
        lib/ui/widget/Text.cpp
        lib/ui/widget/TextFilter.cpp
)
target_sources(ui PUBLIC FILE_SET HEADERS BASE_DIRS lib FILES ${HEADERS})
target_compile_features(ui PUBLIC cxx_std_23)
target_include_directories(ui PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/lib)
target_link_libraries(ui PRIVATE imgui::imgui implot::implot imgui::glfw_opengl3)

strict_build_mode(ui)

# What tests of libui and of the programs built on it share: frames drawn with ImGui's null
# backends, with no window, so that they run where there is no display, and input given and
# windows looked at in libui's types, ImGui behind them as it is behind libui.
add_library(ui_test_support STATIC tests/support/HeadlessUi.cpp)
target_include_directories(ui_test_support PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/tests/support)
target_link_libraries(ui_test_support PUBLIC ui PRIVATE imgui::imgui imgui::null)
strict_build_mode(ui_test_support)

if (BUILD_TESTING)
    add_subdirectory(tests)
endif ()
