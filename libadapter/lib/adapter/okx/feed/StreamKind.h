#pragma once

#include <cstdint>
#include <string_view>

#include "tools/str/NameFormatter.h"

namespace scoof::adapter::okx {
    // OKX's streams of market data, which serve different channels.
    enum class StreamKind: std::uint8_t {
        Public,   // best bids and asks, books and funding rates
        Business, // trades and candles
    };

    // Its name, for logs of the streams' connections.
    [[nodiscard]]
    constexpr std::string_view to_string(const StreamKind kind) noexcept {
        switch (kind) {
            case StreamKind::Public:   return "public";
            case StreamKind::Business: return "business";
        }
        return "?";
    }
}

template<>
struct std::formatter<scoof::adapter::okx::StreamKind>: scoof::NameFormatter<scoof::adapter::okx::StreamKind> {};
