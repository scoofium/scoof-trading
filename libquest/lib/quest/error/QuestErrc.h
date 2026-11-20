#pragma once

#include <cstdint>
#include <string_view>

namespace scoof::quest {
    // Why an item of the model was not written as a line.
    enum class QuestErrc: std::uint8_t {
        line_refused, // the line buffer refused it, as for a table's name QuestDB does not take
        book_refused, // the book would not take the update: of another precision, or stale
        out_of_range, // a whole number beyond what a LONG holds
    };

    [[nodiscard]]
    constexpr std::string_view to_string(const QuestErrc errc) noexcept {
        switch (errc) {
            case QuestErrc::line_refused: return "line refused";
            case QuestErrc::book_refused: return "book update refused";
            case QuestErrc::out_of_range: return "out of range";
        }
        return "?";
    }
}
