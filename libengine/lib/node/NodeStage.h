#pragma once

#include <cstdint>

namespace scoof {
    // How far a Node has started: each step needs the one before.
    enum class NodeStage: std::uint8_t {
        Stopped,    // nothing runs: not started yet, or stopped
        Data,       // the data engine and its clients
        Execution,  // and the execution engine and its clients
        Strategies, // and the strategies
    };
}
