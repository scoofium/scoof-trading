include(FetchContent)

# ImPlot, the plots over Dear ImGui that libui's charts are made of, at a release that builds
# against the ImGui of ImGui.cmake: v1.1 supports ImGui 1.93, which its own CI builds it with.
# Like ImGui, it has no CMake build of its own; its demo is left out. Its obsolete functions
# are left out as ImGui's are.
FetchContent_Declare(
        implot
        URL https://github.com/epezent/implot/archive/refs/tags/v1.1.tar.gz
        URL_HASH SHA256=f13e1e111db2df1687e1568644429c2184eb5115867dc76bb0a8bd17a2e72ae8
        SYSTEM
        EXCLUDE_FROM_ALL
)

FetchContent_MakeAvailable(implot)

add_library(implot STATIC EXCLUDE_FROM_ALL
        ${implot_SOURCE_DIR}/implot.cpp
        ${implot_SOURCE_DIR}/implot_items.cpp
)
target_include_directories(implot SYSTEM PUBLIC ${implot_SOURCE_DIR})
target_compile_definitions(implot PUBLIC IMPLOT_DISABLE_OBSOLETE_FUNCTIONS)
target_link_libraries(implot PUBLIC imgui)
add_library(implot::implot ALIAS implot)
