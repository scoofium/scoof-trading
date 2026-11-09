// The viewer: a window of the bars the downloader fetched, as candles, of the instrument chosen
// in it among those under --data, or of --instrument. See visualizer/options/VisualizerOptions.h
// for the options, and visualizer/view/Viewer.h for what it shows.
//
// It reads the downloader's files only, knowing no venue: an instrument is its id. The layout
// of its windows is kept between runs (visualizer/options/LayoutFile.h). Exits 0 once its window is
// closed, 1 if none could be opened, 2 for options it cannot take.

#include <cstdio>
#include <filesystem>
#include <format>
#include <print>
#include <system_error>
#include <string_view>
#include <vector>

#include "ui/app/Window.h"
#include "ui/app/WindowOptions.h"
#include "visualizer/options/LayoutFile.h"
#include "visualizer/view/Viewer.h"
#include "visualizer/options/VisualizerOptions.h"

int main(const int argc, char** argv) {
    namespace visualizer = scoof::visualizer;
    const auto usage = [] { return std::format("usage: scoof_visualizer\n{}", visualizer::VISUALIZER_USAGE); };
    const std::vector<std::string_view> args(argv + 1, argv + argc);
    const auto options = visualizer::parse_visualizer_options(args);
    if (!options) {
        std::println(stderr, "error: {}\n{}", options.error().detail, usage());
        return 2;
    }
    if (options->help) {
        std::println("{}", usage());
        return 0;
    }

    // ImGui writes the layout to its file, but makes no directory for it. Without one, the
    // layout is not kept, which is no reason not to show the bars.
    auto layout = options->layout ? options->layout : visualizer::default_layout_file();
    if (layout && layout->has_parent_path()) {
        std::error_code error;
        static_cast<void>(std::filesystem::create_directories(layout->parent_path(), error)); // false for one there already: `error` says what matters
        if (error) {
            std::println(stderr, "warning: the layout is not kept: {}: {}", layout->parent_path().string(), error.message());
            layout.reset();
        }
    }

    // The bars asked for start loading before the window opens, as the window takes a moment too.
    visualizer::Viewer viewer(options->settings);
    if (options->instrument) {
        viewer.open(*options->instrument, options->bars);
    }
    auto window = scoof::ui::Window::open({.title = "scoof visualizer", .context = {.settings_file = layout}});
    if (!window) {
        std::println(stderr, "error: {}", window.error().detail);
        return 1;
    }
    window->run([&viewer] { viewer.draw(); });
    return 0;
}
