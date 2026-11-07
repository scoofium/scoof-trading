#pragma once

#include <chrono>
#include <optional>
#include <string_view>

#include "engine/indicator/Absorption.h"
#include "engine/indicator/AbsorptionSide.h"
#include "engine/indicator/LiquidationFlow.h"
#include "model/domain/InstrumentId.h"
#include "model/domain/Price.h"
#include "model/domain/Quantity.h"
#include "model/liquidation/Liquidation.h"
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
    // It gets in and out with market orders: at once, across the spread, for a taker's fee.
    //
    // It needs quotes that tell the top of the book: a venue's, live; in a backtest, those a
    // replayed order book makes. With trades alone it never trades.
    //
    // Asked to (AbsorptionTerms::liquidations), it follows a level only if the venue pushed
    // liquidations of the side whose flow it absorbed within the window, longs at the bid,
    // shorts at the ask, as indicator::LiquidationFlow tells; or only if it pushed none. A level
    // the rule leaves out is not looked at again while it stands, as one that is followed.
    class AbsorptionFollow final: public PositionHolder {
    public:
        AbsorptionFollow(RobotContext context, Reporter& reporter, InstrumentId instrument, Quantity<> qty, const AbsorptionTerms& terms);

    protected:
        void on_start() override;
        void on_stop() override;
        void on_trade(const TradeTick& trade) override;
        void on_quote(const QuoteTick& quote) override;
        void on_liquidation(const Liquidation& liquidation) override;
        void on_orders_done() override;

    private:
        // Enters, or leaves, as the indicator now tells.
        void act();

        // Whether `side` is absorbing, as the terms have it.
        [[nodiscard]]
        bool absorbing(const indicator::AbsorptionSide& side) const noexcept;

        // Whether the liquidations the terms ask about let it follow `side`, 1 the bid, -1 the
        // ask; saying, if not, why it does not.
        [[nodiscard]]
        bool allowed(int side, const indicator::AbsorptionSide& at);

        // Goes with the level `at`, which absorbs: long for the bid, 1, short for the ask, -1.
        void enter(int side, const indicator::AbsorptionSide& at);
        // Out of the position, saying `why`.
        void leave(std::string_view why);
        // Closes the position, now, or once its open order is done, or with the next tick if the
        // risk limits refuse its order.
        void close();
        void forget_timer();

        AbsorptionTerms _terms;
        indicator::Absorption _absorption;
        indicator::LiquidationFlow _liquidations;
        int _side = 0;                     // 1 long, -1 short, 0 out
        bool _leaving = false;             // the order that closes it has not gone yet
        Price<> _level{0, 0};              // the level followed, while in
        std::optional<Price<>> _last_bid;  // the levels entered at last, not to enter there again at once
        std::optional<Price<>> _last_ask;
        std::optional<TimerId> _timer;     // of the hold, while in
    };

    // AbsorptionFollow as the robot offers it, "absorption", with its parameters in a strategy file:
    // "instrument", the program's by default, "qty", "window" and "hold" in seconds, "ratio",
    // "kept" in percent, and "liquidations": ignore, the default, require or avoid. It asks for risk limits of its size: it never holds more, nor
    // sends more at once.
    [[nodiscard]]
    StrategyFactory absorption_follow_factory();
}
