#pragma once

#include <cstddef>
#include <cstdint>

namespace scoof {
    // Why the risk engine denied an order command.
    enum class RiskDenial: std::uint8_t {
        Halted,             // trading is halted
        NotReducing,        // trading is reducing, and the order would not reduce the position
        UnknownInstrument,  // the instrument is not among those loaded
        InvalidTerms,       // a modify to a size finer than the instrument allows
        BelowMinQuantity,   // smaller than the instrument allows
        AboveMaxQuantity,   // larger than the instrument allows
        BelowMinNotional,   // worth less than the instrument allows
        OrderQuantityLimit, // larger than RiskLimits::max_order_quantity
        OrderNotionalLimit, // worth more than RiskLimits::max_order_notional
        PositionLimit,      // would let the position grow beyond RiskLimits' maximum
        OpenOrdersLimit,    // one open order too many, of the instrument or of all
        PriceBand,          // a price too far from the reference price
        NoReferencePrice,   // a limit needs a reference price, and there is none
        SubmitRate,         // too many submits in the window
        ModifyRate,         // too many modifies in the window
    };

    inline constexpr std::size_t RISK_DENIALS = static_cast<std::size_t>(RiskDenial::ModifyRate) + 1;
}
