#pragma once

#include <cstdint>
#include <string_view>

#include "tools/str/NameFormatter.h"

namespace scoof {
    // What an OrderBookDelta does to a book.
    enum class BookAction: std::uint8_t {
        Add,    // a level appears
        Update, // a level's size changes
        Delete, // a level goes
        Clear,  // every level of both sides goes
    };

    // Its name, for reports and logs.
    [[nodiscard]]
    constexpr std::string_view to_string(const BookAction action) noexcept {
        switch (action) {
            case BookAction::Add:    return "add";
            case BookAction::Update: return "update";
            case BookAction::Delete: return "delete";
            case BookAction::Clear:  return "clear";
        }
        return "?";
    }
}

template<>
struct std::formatter<scoof::BookAction>: scoof::NameFormatter<scoof::BookAction> {};
