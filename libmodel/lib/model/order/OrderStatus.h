#pragma once

#include <cstdint>

namespace scoof {
    // Where an order is in its life. Rejected, Canceled, Expired and Filled are final.
    enum class OrderStatus: std::uint8_t {
        Initialized,     // made, not yet sent
        Submitted,       // sent to the venue, not yet acknowledged
        Accepted,        // working on the venue
        Triggered,       // a stop order whose trigger was reached: working as a market or limit order
        PartiallyFilled, // working, with part of it filled
        Filled,          // all of it filled
        Canceled,        // canceled, by its owner or the venue, perhaps after part of it filled
        Expired,         // its time in force ran out
        Rejected,        // refused, by the venue or before it was sent
    };

    // Whether an order of `status` may still trade.
    [[nodiscard]]
    constexpr bool is_open(const OrderStatus status) noexcept {
        switch (status) {
            case OrderStatus::Submitted:
            case OrderStatus::Accepted:
            case OrderStatus::Triggered:
            case OrderStatus::PartiallyFilled:
                return true;
            case OrderStatus::Initialized:
            case OrderStatus::Filled:
            case OrderStatus::Canceled:
            case OrderStatus::Expired:
            case OrderStatus::Rejected:
                return false;
        }
        return false;
    }

    // Whether `status` is final: nothing more happens to the order.
    [[nodiscard]]
    constexpr bool is_closed(const OrderStatus status) noexcept {
        return status == OrderStatus::Filled || status == OrderStatus::Canceled || status == OrderStatus::Expired || status == OrderStatus::Rejected;
    }
}
