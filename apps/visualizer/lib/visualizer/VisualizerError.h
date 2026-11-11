#pragma once

#include <string>

#include "visualizer/VisualizerErrc.h"

namespace scoof::visualizer {
    // Why the viewer cannot show what it was asked to: no file of the bars, or one that could
    // not be read through.
    struct VisualizerError final {
        VisualizerErrc errc = VisualizerErrc::no_data;
        std::string detail; // what and where, for people
    };
}
