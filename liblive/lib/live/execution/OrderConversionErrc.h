#pragma once

#include <cstdint>
#include <string_view>

namespace scoof::live {
    // Why an order, or a change to one, cannot be made into a venue's request.
    enum class OrderConversionErrc: std::uint8_t {
        unsupported_instrument, // a kind of instrument the client does not trade
        unsupported_order,      // a kind of order, or terms of one, the client does not place or amend
        invalid_client_order_id, // an id the venue does not take
        invalid_quantity,       // a quantity the venue cannot be told: too large, or no whole size of its own
        missing_price,          // a limit order without a price, or a stop without its trigger price
        nothing_to_amend,       // a change that changes nothing
    };

    // In words, for error messages.
    [[nodiscard]]
    constexpr std::string_view to_string(const OrderConversionErrc errc) noexcept {
        switch (errc) {
            case OrderConversionErrc::unsupported_instrument:  return "unsupported instrument";
            case OrderConversionErrc::unsupported_order:       return "unsupported order";
            case OrderConversionErrc::invalid_client_order_id: return "invalid client order id";
            case OrderConversionErrc::invalid_quantity:        return "invalid quantity";
            case OrderConversionErrc::missing_price:           return "missing price";
            case OrderConversionErrc::nothing_to_amend:        return "nothing to amend";
        }
        return "?";
    }
}
