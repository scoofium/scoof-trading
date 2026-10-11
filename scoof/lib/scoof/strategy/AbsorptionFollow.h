#pragma once

#include <chrono>
#include <optional>

#include "engine/indicator/Absorption.h"
#include "engine/indicator/AbsorptionSide.h"
#include "model/domain/InstrumentId.h"
#include "model/domain/Price.h"
#include "model/domain/Quantity.h"
#include "model/order/Order.h"
#include "model/order/event/OrderEvent.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"
#include "robot/strategy/StrategyFactory.h"
#include "scoof/strategy/AbsorptionTerms.h"
#include "scoof/strategy/PositionHolder.h"

namespace scoof::strategies {
    using robot::StrategyFactory;

    // Trades with whoever absorbs the flow: long when the best bid takes aggressive selling
    // and holds, short when the best ask takes aggressive buying and holds, as
    // indicator::Absorption tells of the instrument's trades and quotes. It is in one position
    // at a time, of `qty`, and leaves it when the level it followed gives way, the bid falling
    // below it or the ask rising above, or after `hold`, whichever is first. It does not enter
    // at a level twice running. An example of a strategy, not one to trade.
    //
    // It enters by joining the level that absorbs, never across the spread: a post-only limit
    // order at its price, which waits its turn there, for a maker's fee and no spread paid. That
    // order is withdrawn if the level gives way first, or if it is not filled within `wait`; its
    // first fill is the position, whatever of the order is left being withdrawn.
    //
    // It leaves as it came, with an order that rests: the position offered at the best ask, or
    // bid for at the best bid, post-only, so that no spread is paid and a maker's fee is. That
    // order waits `exit_wait`; not filled by then, or refused, it is taken back and a market
    // order does it. With no `exit_wait` the market order goes at once.
    //
    // It needs quotes that tell the top of the book: a venue's, live; in a backtest, those a
    // replayed order book makes. With trades alone it never trades.
    class AbsorptionFollow final: public PositionHolder {
    public:
        AbsorptionFollow(RobotContext context, Reporter& reporter, InstrumentId instrument, Quantity<> qty, const AbsorptionTerms& terms);

    protected:
        void on_start() override;
        void on_stop() override;
        void on_trade(const TradeTick& trade) override;
        void on_quote(const QuoteTick& quote) override;
        void on_order_event(const Order& order, const OrderEvent& event) override;

    private:
        // Enters, or leaves, as the indicator now tells.
        void act();

        // Whether `side` is absorbing, as the terms have it.
        [[nodiscard]]
        bool absorbing(const indicator::AbsorptionSide& side) const noexcept;

        // Joins `side`'s level, which absorbs, with a post-only limit order: in once it is filled.
        void join(int direction, const indicator::AbsorptionSide& side);
        void leave(std::string_view why);
        // Offers the position at the other side's best, to wait `exit_wait` there; false if
        // no such order went.
        [[nodiscard]]
        bool offer_out();
        // Out with a market order, now, or with the next tick if it cannot be sent.
        void take_out();
        // Out of the position: free to follow the next level.
        void left();
        // Takes its entry order back, not filled.
        void withdraw(std::string_view why);
        // In a position of `direction`, at the level it followed: to be held `hold` at most.
        void entered(int direction);
        void forget_timer();

        AbsorptionTerms _terms;
        indicator::Absorption _absorption;
        int _direction = 0;                  // 1 long, -1 short, 0 out
        int _joining = 0;                    // 1 or -1 while an entry order rests, for that side
        bool _leaving = false;               // while the order that takes it out rests
        bool _out_due = false;               // a market order is to take it out, and has not gone yet
        Price<> _level{0, 0};                // the level followed, while in or joining
        std::optional<Price<>> _last_bid;    // the levels entered at last, not to enter there again at once
        std::optional<Price<>> _last_ask;
        std::optional<TimerId> _timer;       // of the hold, while in; of the wait, while joining or leaving
    };

    // AbsorptionFollow as the robot offers it, "absorption", with its parameters in a strategy file:
    // "instrument", the program's by default, "qty", "window" and "hold" in seconds, "ratio",
    // "kept" in percent, "wait", the seconds its entry order waits at the level, and
    // "exit-wait", those the order that takes it out waits before the market does. It asks
    // for risk limits of its size: it never holds more, nor sends more at once.
    [[nodiscard]]
    StrategyFactory absorption_follow_factory();
}
