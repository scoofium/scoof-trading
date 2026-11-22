#pragma once

#include <cstdint>
#include <string_view>

namespace scoof::tsdb {
    // Why a table was not made.
    enum class TableErrc: std::uint8_t {
        refused,     // the database answered, and would not make it
        unreachable, // the database was not reached, or its answer was lost
    };

    [[nodiscard]]
    constexpr std::string_view to_string(const TableErrc errc) noexcept {
        switch (errc) {
            case TableErrc::refused:     return "refused";
            case TableErrc::unreachable: return "unreachable";
        }
        return "?";
    }
}
