#pragma once

#include <compare>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string_view>

#include "tools/str/CString.h"

namespace scoof {
    // An instrument as a venue names it: "<symbol>.<venue>", e.g. "BTCUSDT-PERP.BINANCE". The
    // venue follows the last '.', so a symbol may contain dots and dashes itself.
    //
    // Kept as the one string with the position of the separator, so that the whole id, which
    // keys and topics are built from, the symbol and the venue are all views, without allocating.
    class InstrumentId final {
    public:
        static constexpr std::size_t MAX_LEN = 46; // with the size and separator, 48 bytes

        // Parses "<symbol>.<venue>"; nothing if either part is empty or the whole is too long.
        [[nodiscard]]
        static constexpr std::optional<InstrumentId> from(const std::string_view id) noexcept {
            const auto dot = id.rfind('.');
            if (dot == std::string_view::npos || dot == 0 || dot + 1 == id.size() || id.size() > MAX_LEN) {
                return std::nullopt;
            }
            return InstrumentId(id, static_cast<std::uint8_t>(dot));
        }

        [[nodiscard]]
        static constexpr std::optional<InstrumentId> from(const std::string_view symbol, const std::string_view venue) noexcept {
            // The venue is what follows the last '.', so it cannot contain one.
            if (symbol.empty() || venue.empty() || venue.contains('.') || symbol.size() + 1 + venue.size() > MAX_LEN) {
                return std::nullopt;
            }
            CString<MAX_LEN> value;
            // Each fits, as checked above.
            static_cast<void>(value.append(symbol));
            static_cast<void>(value.push_back('.'));
            static_cast<void>(value.append(venue));
            return InstrumentId(value.view(), static_cast<std::uint8_t>(symbol.size()));
        }

        // The whole id, "<symbol>.<venue>".
        [[nodiscard]]
        constexpr std::string_view value() const noexcept {
            return _value.view();
        }

        [[nodiscard]]
        constexpr std::string_view symbol() const noexcept {
            return value().substr(0, _dot);
        }

        [[nodiscard]]
        constexpr std::string_view venue() const noexcept {
            return value().substr(_dot + 1);
        }

        // The separator's position follows from the value, so comparing the value is enough.
        friend constexpr bool operator==(const InstrumentId& a, const InstrumentId& b) noexcept {
            return a._value == b._value;
        }

        friend constexpr std::strong_ordering operator<=>(const InstrumentId& a, const InstrumentId& b) noexcept {
            return a._value <=> b._value;
        }

    private:
        constexpr InstrumentId(const std::string_view value, const std::uint8_t dot) noexcept:
            _value(CString<MAX_LEN>::from_unchecked(value)),
            _dot(dot) {}

        CString<MAX_LEN> _value;
        std::uint8_t _dot;
    };
}

template<>
struct std::hash<scoof::InstrumentId> {
    [[nodiscard]]
    std::size_t operator()(const scoof::InstrumentId& id) const noexcept {
        return std::hash<scoof::CString<scoof::InstrumentId::MAX_LEN>>{}(id.value());
    }
};
