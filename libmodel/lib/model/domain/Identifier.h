#pragma once

#include <compare>
#include <cstddef>
#include <functional>
#include <optional>
#include <string_view>

#include "tools/str/CString.h"

namespace scoof {
    // A name of up to N characters, held inline. Tag tells otherwise identical ids apart, so
    // that a client's order id cannot be passed where a venue's is meant.
    template<std::size_t N, typename Tag>
    class Identifier final {
    public:
        static constexpr std::size_t MAX_LEN = N;

        // Nothing for an empty value, or one longer than MAX_LEN.
        [[nodiscard]]
        static constexpr std::optional<Identifier> from(const std::string_view value) noexcept {
            if (value.empty()) {
                return std::nullopt;
            }
            const auto held = CString<N>::from(value);
            if (!held) {
                return std::nullopt;
            }
            return Identifier(*held);
        }

        [[nodiscard]]
        constexpr std::string_view value() const noexcept {
            return _value.view();
        }

        friend constexpr bool operator==(const Identifier& a, const Identifier& b) noexcept {
            return a._value == b._value;
        }

        friend constexpr std::strong_ordering operator<=>(const Identifier& a, const Identifier& b) noexcept {
            return a._value <=> b._value;
        }

    private:
        explicit constexpr Identifier(const CString<N>& value) noexcept:
            _value(value) {}

        CString<N> _value;
    };

    struct ClientOrderIdTag;
    struct VenueOrderIdTag;
    struct TradeIdTag;

    // An order's id as its owner gives it, known from the start: Bybit's orderLinkId.
    using ClientOrderId = Identifier<36, ClientOrderIdTag>;
    // An order's id as the venue gives it, known once it accepts the order: Bybit's orderId.
    using VenueOrderId = Identifier<36, VenueOrderIdTag>;
    // A trade's id on the venue: Bybit's execId. 36 characters fit a UUID.
    using TradeId = Identifier<36, TradeIdTag>;
}

template<std::size_t N, typename Tag>
struct std::hash<scoof::Identifier<N, Tag>> {
    [[nodiscard]]
    std::size_t operator()(const scoof::Identifier<N, Tag>& id) const noexcept {
        return std::hash<std::string_view>{}(id.value());
    }
};
