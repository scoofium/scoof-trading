#pragma once

#include <array>
#include <cstdint>
#include <string_view>

#include "protocol/common/NamedEnum.h"

namespace scoof::okx {
    using protocol::to_string;

    // The order book channels, by how much of the book they send and how often.
    enum class BookDepth: std::uint8_t {
        Bbo,          // best bid and ask, a snapshot on every change
        Books5,       // 5 levels, a snapshot every 100 ms while the book changes
        Books,        // 400 levels, a snapshot then updates every 100 ms
        Books50L2Tbt, // 50 levels, a snapshot then an update per change; VIP, after login
        BooksL2Tbt    // 400 levels, likewise; VIP, after login
    };

    // The channel names.
    constexpr auto enum_names(BookDepth) noexcept {
        return std::to_array<std::string_view>({"bbo-tbt", "books5", "books", "books50-l2-tbt", "books-l2-tbt"});
    }
}
