#pragma once

#include <expected>
#include <optional>
#include <variant>

#include "model/domain/Identifier.h"
#include "model/domain/Price.h"
#include "model/domain/Quantity.h"
#include "model/order/OrderSide.h"
#include "model/order/OrderType.h"
#include "model/order/TimeInForce.h"
#include "sim/matching/MatchRefusal.h"
#include "tools/Overloaded.h"

namespace scoof::sim {
    // An order as the matcher works it: what of it is still to fill, at what terms, and in which
    // of the states the matcher works an order in. The state, not the order's type, is what the
    // matcher asks of it: a stop order, once its trigger is reached, works as a market or a limit
    // order does, so it moves from Waiting to Taking or Resting. Each state holds only what it
    // needs, so that a market order with a price, or a trigger price on an order no longer
    // waiting for one, cannot be. A value, of whichever thread holds it: an OrderMatcher's.
    struct WorkingOrder final {
        // A stop order before the market reaches its trigger price, and what it works as then:
        // a limit order at `limit`, post-only if so, or a market order without one.
        struct Waiting final {
            Price trigger;
            std::optional<Price> limit{};
            bool post_only = false;

            friend constexpr bool operator==(const Waiting&, const Waiting&) noexcept = default;
        };

        // A market order, or a stop market order triggered: it takes the market's price, all
        // of it at once, as soon as there is a market.
        struct Taking final {
            friend constexpr bool operator==(const Taking&, const Taking&) noexcept = default;
        };

        // An order at its limit price, a limit order or a stop limit order triggered: it takes
        // what is marketable at once, and rests at its price otherwise.
        struct Resting final {
            Price price;
            bool post_only = false;
            // What stands ahead of it at its price, while it rests: what the price showed when it
            // came there, less what has traded there since. The matcher's to keep; unknown until
            // the market has shown its price.
            std::optional<Quantity> ahead{};

            friend constexpr bool operator==(const Resting&, const Resting&) noexcept = default;
        };

        using State = std::variant<Waiting, Taking, Resting>;

        ClientOrderId id;
        OrderSide side = OrderSide::Buy;
        Quantity leaves;
        TimeInForce time_in_force = TimeInForce::GoodTillCancel;
        State state = Taking{};

        // An order of `type` as the matcher first works it: a stop Waiting, a market order
        // Taking, a limit order Resting. Refused as prices_unfit when `price` and `trigger_price`
        // are not exactly those `type` has. `post_only` counts only for a type with a price.
        [[nodiscard]]
        static constexpr std::expected<WorkingOrder, MatchRefusal> from(const ClientOrderId& id, const OrderSide side, const OrderType type,
                                                                        const Quantity leaves, const std::optional<Price> price,
                                                                        const std::optional<Price> trigger_price,
                                                                        const TimeInForce time_in_force = TimeInForce::GoodTillCancel,
                                                                        const bool post_only = false) {
            if (has_price(type) != price.has_value() || has_trigger(type) != trigger_price.has_value()) {
                return std::unexpected(MatchRefusal::prices_unfit);
            }
            const bool posted = post_only && price.has_value();
            State state = Taking{};
            if (trigger_price) {
                state = Waiting{.trigger = *trigger_price, .limit = price, .post_only = posted};
            } else if (price) {
                state = Resting{.price = *price, .post_only = posted};
            }
            return WorkingOrder{.id = id, .side = side, .leaves = leaves, .time_in_force = time_in_force, .state = state};
        }

        // Its limit price, now or once triggered; nothing for one that takes the market's.
        [[nodiscard]]
        constexpr std::optional<Price> price() const noexcept {
            return std::visit(Overloaded{
                [](const Waiting& waiting) { return waiting.limit; },
                [](const Taking&) { return std::optional<Price>(); },
                [](const Resting& resting) { return std::optional(resting.price); },
            }, state);
        }

        // The trigger price it waits for; nothing once there is none to wait for.
        [[nodiscard]]
        constexpr std::optional<Price> trigger_price() const noexcept {
            return std::visit(Overloaded{
                [](const Waiting& waiting) { return std::optional(waiting.trigger); },
                [](const Taking&) { return std::optional<Price>(); },
                [](const Resting&) { return std::optional<Price>(); },
            }, state);
        }
    };
}
