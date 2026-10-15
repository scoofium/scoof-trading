#pragma once

#include <cstdint>
#include <string_view>

#include "tools/str/NameFormatter.h"

namespace scoof {
    // How far a Node has started: each step needs the one before.
    enum class NodeStage: std::uint8_t {
        Stopped,    // nothing runs: not started yet, or stopped
        Data,       // the data engine and its clients
        Execution,  // and the execution engine and its clients
        Strategies, // and the strategies
    };

    // Its name, for logs.
    [[nodiscard]]
    constexpr std::string_view to_string(const NodeStage stage) noexcept {
        switch (stage) {
            case NodeStage::Stopped:    return "stopped";
            case NodeStage::Data:       return "data";
            case NodeStage::Execution:  return "execution";
            case NodeStage::Strategies: return "strategies";
        }
        return "?";
    }
}

template<>
struct std::formatter<scoof::NodeStage>: scoof::NameFormatter<scoof::NodeStage> {};
