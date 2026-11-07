#pragma once

#include <cstdint>
#include <string_view>

#include "tools/str/NameFormatter.h"

namespace scoof::adapter {
    // What a market feed is subscribed to, by the subscribe_*() that asked for it.
    enum class FeedData: std::uint8_t {
        Quotes,
        Trades,
        Bars,
        Book,
        Funding,
        Liquidations,
    };

    // Its name, for reports and logs.
    [[nodiscard]]
    constexpr std::string_view to_string(const FeedData data) noexcept {
        switch (data) {
            case FeedData::Quotes:       return "quotes";
            case FeedData::Trades:       return "trades";
            case FeedData::Bars:         return "bars";
            case FeedData::Book:         return "book";
            case FeedData::Funding:      return "funding";
            case FeedData::Liquidations: return "liquidations";
        }
        return "?";
    }
}

template<>
struct std::formatter<scoof::adapter::FeedData>: scoof::NameFormatter<scoof::adapter::FeedData> {};
