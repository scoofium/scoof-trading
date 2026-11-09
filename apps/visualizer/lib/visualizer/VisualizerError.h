#pragma once

#include <string>

#include "visualizer/VisualizerErrc.h"

namespace scoof::visualizer {
    struct VisualizerError final {
        VisualizerErrc errc = VisualizerErrc::invalid_value;
        std::string detail; // what and where, for people
    };
}
