#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace scoof {
    // Why the risk engine denied an order command.
    enum class RiskDenial: std::uint8_t {
        Halted,                 // trading is halted
        NotReducing,            // trading is reducing, and the order would not reduce the position
        UnknownInstrument,      // the instrument is not among those loaded
        InvalidTerms,           // a modify to a size finer than the instrument allows
        BelowMinQuantity,       // smaller than the instrument allows
        AboveMaxQuantity,       // larger than the instrument allows
        AboveMaxMarketQuantity, // a market or stop-market order larger than the instrument allows one
        BelowMinNotional,       // worth less than the instrument allows
        OrderQuantityLimit,     // larger than RiskLimits::max_order_quantity
        OrderNotionalLimit,     // worth more than RiskLimits::max_order_notional
        PositionLimit,          // would let the position grow beyond RiskLimits' maximum
        OpenOrdersLimit,        // one open order too many, of the instrument or of all
        PriceBand,              // a price too far from the reference price
        NoReferencePrice,       // a limit needs a reference price, and there is none
        NotHeld,                // a sell of a pair beyond what is held of its base currency
        NotAffordable,          // a buy of a pair beyond what the free balance of its quote currency pays for
        SubmitRate,             // too many submits in the window
        ModifyRate,             // too many modifies in the window
    };

    // In words, for a summary.
    [[nodiscard]]
    constexpr std::string_view to_string(const RiskDenial denial) noexcept {
        switch (denial) {
            case RiskDenial::Halted:
                return "trading halted";
            case RiskDenial::NotReducing:
                return "not reducing";
            case RiskDenial::UnknownInstrument:
                return "unknown instrument";
            case RiskDenial::InvalidTerms:
                return "invalid terms";
            case RiskDenial::BelowMinQuantity:
                return "below the minimum quantity";
            case RiskDenial::AboveMaxQuantity:
                return "above the maximum quantity";
            case RiskDenial::AboveMaxMarketQuantity:
                return "above the maximum quantity of a market order";
            case RiskDenial::BelowMinNotional:
                return "below the minimum notional";
            case RiskDenial::OrderQuantityLimit:
                return "order quantity limit";
            case RiskDenial::OrderNotionalLimit:
                return "order notional limit";
            case RiskDenial::PositionLimit:
                return "position limit";
            case RiskDenial::OpenOrdersLimit:
                return "open orders limit";
            case RiskDenial::PriceBand:
                return "price band";
            case RiskDenial::NoReferencePrice:
                return "no reference price";
            case RiskDenial::NotHeld:
                return "not held";
            case RiskDenial::NotAffordable:
                return "not affordable";
            case RiskDenial::SubmitRate:
                return "submit rate";
            case RiskDenial::ModifyRate:
                return "modify rate";
        }
        return "denied";
    }

    inline constexpr std::size_t RISK_DENIALS = static_cast<std::size_t>(RiskDenial::ModifyRate) + 1;
}
