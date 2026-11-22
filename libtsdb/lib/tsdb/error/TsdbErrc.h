#pragma once

#include <cstdint>
#include <string_view>

namespace scoof::tsdb {
    // Why an item of the model was not written as a line.
    enum class TsdbErrc: std::uint8_t {
        line_refused, // the line buffer refused it, as for a table's name QuestDB does not take
        book_stale,   // the update was not past the book's last: sent again, or late; the book goes on
        book_refused, // the book would not take the update, of another precision: forgotten until a snapshot
        out_of_range, // a whole number beyond what a LONG holds
    };

    [[nodiscard]]
    constexpr std::string_view to_string(const TsdbErrc errc) noexcept {
        switch (errc) {
            case TsdbErrc::line_refused: return "line refused";
            case TsdbErrc::book_stale:   return "stale book update";
            case TsdbErrc::book_refused: return "book update refused";
            case TsdbErrc::out_of_range: return "out of range";
        }
        return "?";
    }
}
