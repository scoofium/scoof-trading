#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include "model/domain/InstrumentId.h"
#include "model/domain/Money.h"
#include "model/domain/Quantity.h"
#include "model/order/Order.h"
#include "model/order/event/OrderEvent.h"
#include "model/position/Position.h"
#include "robot/Robot.h"
#include "robot/report/Reporter.h"

namespace scoof::strategies {
    // What the robot gives a strategy to work with; see librobot.
    using robot::Reporter;
    using robot::RobotContext;
    using robot::RobotStrategy;

    // The base of a strategy that holds a position of one size in one instrument, long, short
    // or none, and moves between them with market orders: what such strategies share, so that
    // each is only its signal. It sizes itself at the instrument's size step, trades to the
    // position asked for by hold(), says what becomes of its orders and its position, and
    // closes the position when it stops.
    //
    // It never trades on top of an order of its own still open, which would trade the same
    // move twice: a strategy waits for it instead, and is called back with the engine's
    // on_orders_done() once it is done, rather than asking again with every tick.
    //
    // It trades what an order can: the position down to the size step, and a difference from
    // the position asked for of less than the instrument's least order is none. A pair, which
    // a cash account cannot sell short, is held flat where a short is asked for; and as the
    // venue takes the fee of a buy from the base currency bought, a long of it is a little
    // less than the size, which is not bought again.
    //
    // It says what it does to `reporter`, which must outlive it.
    class PositionHolder: public RobotStrategy {
    protected:
        // What came of hold().
        enum class Hold {
            done,    // at the position asked for, or its order submitted
            waiting, // an order of its own is open: on_orders_done() comes once it is done
            refused, // its order was not submitted, as the risk limits refused it, and said why
        };

        PositionHolder(std::string_view id, RobotContext context, Reporter& reporter, InstrumentId instrument, Quantity<> qty);

        // Takes the size at the instrument's size step, and what kind of instrument it is:
        // on_start() calls it first. False, saying why, if the instrument is not loaded, or
        // the size does not fit its step: the strategy then trades nothing.
        [[nodiscard]]
        bool size_up();

        // Trades to a position of `direction` times the size: 1 long, -1 short, 0 none, which
        // is what -1 is of a pair; not while an order of its own is open.
        Hold hold(int direction);


        // Cancels its orders and closes its position.
        void on_stop() override;
        void on_order_event(const Order& order, const OrderEvent& event) override;
        void on_position(const Position& position) override;

        [[nodiscard]]
        const InstrumentId& instrument() const noexcept {
            return _instrument;
        }

        // The size, at the instrument's step once size_up() took it.
        [[nodiscard]]
        Quantity<> qty() const noexcept {
            return _qty;
        }

        [[nodiscard]]
        Reporter& reporter() noexcept {
            return _reporter;
        }

    private:
        // Says so if `result` is of an order that was not submitted; whether it was.
        bool submitted(const OrderResult& result);

        // What of `position` an order can trade, in raw units of the size step's precision:
        // its quantity down to the step, below zero for a short.
        [[nodiscard]]
        std::int64_t tradeable(const Position& position) const noexcept;

        // `amount` of the base currency in raw units of the size step's precision, up.
        [[nodiscard]]
        std::int64_t in_steps(Money<> amount) const noexcept;

        Reporter& _reporter;
        InstrumentId _instrument;
        Quantity<> _wanted_qty;
        Quantity<> _qty{0, 0};       // at the instrument's size step, once started
        Quantity<> _step{0, 0};      // the size step, at its precision
        Quantity<> _min_qty{0, 0};   // the least order, at the step's precision
        bool _pair = false;          // a currency pair, never sold short
        std::string _base;           // a pair's base currency, which its buys' fees may be in
        std::int64_t _fees_taken = 0; // by those fees, of the long since it was last flat, as in tradeable()
        bool _said_no_short = false; // told once that a short of a pair is held flat
    };
}
