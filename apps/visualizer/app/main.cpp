// The viewer: a window of the bars the downloader fetched, of one instrument, as candles. See
// visualizer/VisualizerOptions.h for the options, and visualizer/Viewer.h for what it shows.
//
// It reads the downloader's files only, knowing no venue: an instrument is its id. Exits 0
// once its window is closed, 1 if none could be opened, 2 for options it cannot take.

#include <cstdio>
#include <format>
#include <print>
#include <string_view>
#include <vector>

#include "ui/app/Window.h"
#include "ui/app/WindowOptions.h"
#include "visualizer/Viewer.h"
#include "visualizer/VisualizerOptions.h"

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

    // The viewer starts loading before the window opens, as the window takes a moment too.
    visualizer::Viewer viewer(*options->request);
    auto window = scoof::ui::Window::open({.title = std::format("scoof: {}", viewer.title())});
    if (!window) {
        std::println(stderr, "error: {}", window.error().detail);
        return 1;
    }
    window->run([&viewer] { viewer.draw(); });
    return 0;
}
