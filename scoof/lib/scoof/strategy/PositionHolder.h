#pragma once

#include <string_view>

#include "model/domain/InstrumentId.h"
#include "model/domain/Price.h"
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
    // or none, and moves between them with market orders, or out of one with an order that
    // rests: what such strategies share, so that each is only its signal. It sizes itself at the instrument's size step, trades to the
    // position asked for by hold(), says what becomes of its orders and its position, and
    // closes the position when it stops.
    //
    // It says what it does to `reporter`, which must outlive it.
    class PositionHolder: public RobotStrategy {
    protected:
        PositionHolder(std::string_view id, RobotContext context, Reporter& reporter, InstrumentId instrument, Quantity<> qty);

        // Takes the size at the instrument's size step: on_start() calls it first. False,
        // saying why, if the instrument is not loaded, or the size does not fit its step: the
        // strategy then trades nothing.
        [[nodiscard]]
        bool size_up();

        // Trades to a position of `direction` times the size: 1 long, -1 short, 0 none. Not
        // while an order of its own is open, as it would trade on top of it: false then, and
        // if the order was not submitted.
        bool hold(int direction);

        // Offers the whole position at `price`, to close it as a maker: a post-only order
        // that only reduces, and rests until filled or canceled. False if there is no position,
        // while an order of its own is open, and if the order was not submitted.
        bool rest_out(Price<> price);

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
        Quantity<> _wanted_qty;
        Quantity<> _qty{0, 0}; // at the instrument's size step, once started
    };
}
