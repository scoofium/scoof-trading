#pragma once

#include <array>
#include <cstdint>
#include <string_view>

namespace scoof::okx {
    // A snapshot replaces the book; an update changes the levels it lists, a size of 0
    // removing one.
    enum class BookAction: std::uint8_t {
        Snapshot,
        Update
    };

    constexpr auto enum_names(BookAction) noexcept {
        return std::to_array<std::string_view>({"snapshot", "update"});
    }
}
