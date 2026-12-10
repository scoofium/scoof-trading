#pragma once

#include <cstdint>
#include <string_view>

namespace scoof::sim {
    // Why an OrderMatcher refuses an order, or new terms for one.
    enum class MatchRefusal: std::uint8_t {
        nothing_to_fill,      // no quantity left to fill
        prices_unfit,         // a price or trigger price the order has not, or lacks: of its type, or once triggered
        duplicate_id,         // an order of that id is working
        unknown_order,        // no order of that id is working
        trigger_reached,      // a stop whose trigger the market has reached already
        no_market,            // a market order with nothing to trade against
        would_take_liquidity, // a post-only order that would trade at once
    };

    // In words, as a venue's rejection says it.
    [[nodiscard]]
    constexpr std::string_view to_string(const MatchRefusal refusal) noexcept {
        switch (refusal) {
            case MatchRefusal::nothing_to_fill:
                return "nothing to fill";
            case MatchRefusal::prices_unfit:
                return "prices do not fit the order type";
            case MatchRefusal::duplicate_id:
                return "an order of that id is working";
            case MatchRefusal::unknown_order:
                return "no such order working";
            case MatchRefusal::trigger_reached:
                return "the trigger price is reached already";
            case MatchRefusal::no_market:
                return "no market to trade against";
            case MatchRefusal::would_take_liquidity:
                return "a post-only order would take liquidity";
        }
        return "refused";
    }
}
