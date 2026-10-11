#pragma once

#include <chrono>
#include <cstdint>
#include <optional>
#include <string_view>
#include <utility>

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
    // order is withdrawn if it is not filled within `wait`, and for nothing else: a level's
    // best price comes and goes many times a second, and an order taken back each time is
    // never there to be filled. Its first fill is the position, whatever of the order is left
    // being withdrawn.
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
        // Where it is: out of the market, with its entry order resting, in a position, with the
        // order that takes it out resting, or due a market order that does.
        enum class Stage: std::uint8_t { Out, Joining, In, Leaving, Closing };

        // Does what its stage has it do on the indicator's new value.
        void act();

        // Whether `side` is absorbing, as the terms have it.
        [[nodiscard]]
        bool absorbing(const indicator::AbsorptionSide& side) const noexcept;

        // On to `stage`, the timer of the one before forgotten.
        void move_to(Stage stage);

        // Joins the level `at`, which absorbs, with a post-only limit order: in once it is filled.
        void join(int side, const indicator::AbsorptionSide& at);
        // Offers the position at the other side's best, or closes it at once without `exit_wait`.
        void leave(std::string_view why);
        // Closes the position with a market order, now, or with the next tick if it cannot go.
        void close();
        // Asks for its resting order back, its time being up, saying `why`. Its cancelling
        // tells what is next.
        void take_back(std::string_view why);
        // Its resting order is no more, without having done all it was for.
        void ended();

        // A timer `delay` on, kept to be canceled if the stage ends first.
        template<typename F>
        [[nodiscard]]
        TimerId at_time(const std::chrono::milliseconds delay, F run) {
            return at(now() + delay, [this, run = std::move(run)] {
                _timer.reset();
                run();
            });
        }

        AbsorptionTerms _terms;
        indicator::Absorption _absorption;
        Stage _stage = Stage::Out;
        int _side = 0;                     // 1 with the bid, -1 with the ask, unless out
        Price<> _level{0, 0};              // the level followed, unless out
        std::optional<Price<>> _last_bid;  // the levels entered at last, not to enter there again at once
        std::optional<Price<>> _last_ask;
        std::optional<TimerId> _timer;     // of its stage: the wait to get in, the hold, the wait to get out
    };

    // AbsorptionFollow as the robot offers it, "absorption", with its parameters in a strategy file:
    // "instrument", the program's by default, "qty", "window" and "hold" in seconds, "ratio",
    // "kept" in percent, "wait", the seconds its entry order waits at the level, and
    // "exit-wait", those the order that takes it out waits before the market does. It asks
    // for risk limits of its size: it never holds more, nor sends more at once.
    [[nodiscard]]
    StrategyFactory absorption_follow_factory();
}
