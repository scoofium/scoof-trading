#pragma once

#include <cstdint>
#include <string_view>

namespace scoof::store {
    // What a recording keeps of an instrument, a file of its own each period.
    enum class RecordedData: std::uint8_t {
        Trades,
        Quotes,
        Book,
        Funding,
        Liquidations,
    };

    // What a file's name says it holds, after the symbol: "orderbook", as data/'s recordings
    // name theirs.
    [[nodiscard]]
    constexpr std::string_view file_kind(const RecordedData data) noexcept {
        switch (data) {
            case RecordedData::Trades:       return "trades";
            case RecordedData::Quotes:       return "quotes";
            case RecordedData::Book:         return "orderbook";
            case RecordedData::Funding:      return "funding";
            case RecordedData::Liquidations: return "liquidations";
        }
        return "?";
    }
}
