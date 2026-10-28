#pragma once

#include <string_view>

#include "model/domain/InstrumentId.h"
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
    // move twice: a strategy waits for it instead, and is called back with on_orders_done()
    // once it is done, rather than asking again with every tick.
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

        // Takes the size at the instrument's size step: on_start() calls it first. False,
        // saying why, if the instrument is not loaded, or the size does not fit its step: the
        // strategy then trades nothing.
        [[nodiscard]]
        bool size_up();

        // Trades to a position of `direction` times the size: 1 long, -1 short, 0 none; not
        // while an order of its own is open.
        Hold hold(int direction);

        // Whether an order of its own is open; if so, on_orders_done() comes once every one is
        // done. What a strategy asks before it acts on the market, so as not to act at all
        // while its last move is under way.
        [[nodiscard]]
        bool waiting_for_orders();

        // Called once its orders are all done, filled, canceled, rejected or expired, after
        // hold() or waiting_for_orders() found one open: for the strategy to look at the market
        // again, and trade. Not while it stops. Nothing by default.
        virtual void on_orders_done() {}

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

        Reporter& _reporter;
        InstrumentId _instrument;
        bool _waiting = false;            // for its orders to be done, to call on_orders_done()
        bool _done_with_position = false; // done by a fill: on_orders_done() comes with its position
        bool _stopping = false;           // its own orders, canceled on stopping, call nothing back
        Quantity<> _wanted_qty;
        Quantity<> _qty{0, 0}; // at the instrument's size step, once started
    };
}
