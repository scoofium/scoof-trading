# The viewer's primitives over Dear ImGui and ImPlot: a window to draw frames in, layouts, and
# charts of plain columns of numbers, knowing nothing of the model, so that what they show is
# a program's to say. ImGui and ImPlot are public, as what is drawn in a frame is drawn with
# them; GLFW and OpenGL stay behind Window, in its sources and details/.
file(GLOB_RECURSE HEADERS CONFIGURE_DEPENDS lib/*.h)
list(FILTER HEADERS EXCLUDE REGEX "/details/")

add_library(ui STATIC
        lib/ui/app/RequestFrame.cpp
        lib/ui/app/UiContext.cpp
        lib/ui/app/Window.cpp
        lib/ui/layout/Dockspace.cpp
        lib/ui/layout/SideDock.cpp
        lib/ui/layout/StatusBar.cpp
        lib/ui/plot/CandleChart.cpp
        lib/ui/plot/CandleColumns.cpp
        lib/ui/plot/CandleLevels.cpp
        lib/ui/plot/TimeTicks.cpp
)
target_sources(ui PUBLIC FILE_SET HEADERS BASE_DIRS lib FILES ${HEADERS})
target_compile_features(ui PUBLIC cxx_std_23)
target_include_directories(ui PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/lib)
target_link_libraries(ui PUBLIC imgui::imgui implot::implot PRIVATE imgui::glfw_opengl3)

strict_build_mode(ui)

# What tests of libui and of the programs built on it share: frames drawn with ImGui's null
# backends, with no window, so that they run where there is no display.
add_library(ui_test_support INTERFACE)
target_include_directories(ui_test_support INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/tests/support)
target_link_libraries(ui_test_support INTERFACE ui imgui::null)

if (BUILD_TESTING)
    add_subdirectory(tests)
endif ()
