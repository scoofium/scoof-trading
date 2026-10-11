#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

#include "engine/indicator/Ema.h"
#include "model/bar/AggregationSource.h"
#include "model/domain/InstrumentId.h"
#include "model/domain/Quantity.h"
#include "robot/Robot.h"
#include "robot/report/Reporter.h"
#include "robot/strategy/StrategyFactory.h"

namespace scoof::strategies {
    // What the robot gives a strategy to work with; see librobot.
    using robot::Reporter;
    using robot::RobotContext;
    using robot::RobotStrategy;
    using robot::StrategyFactory;

    // Holds a position of `qty` of one instrument: long while a fast EMA of its bars' closes is
    // above a slow one, short while below, switching with a market order at each crossover; the
    // first once both averages are warm. It warms them from the latest bars, and closes its
    // position when it stops. An example of a strategy, not one to trade.
    //
    // It knows nothing of the venue: the same strategy runs on a Node live and in a backtest.
    // It subscribes to the instrument's quotes too, for a risk engine to value its orders by.
    class EmaCross final: public RobotStrategy {
    public:
        // `bars` is a bar specification without its price type, as "1-MINUTE": bars of last
        // prices, the venue's own, or, with AggregationSource::Internal, those the engine builds
        // from the instrument's trades, which have no history to warm up from. `slow` must be
        // longer than `fast`. It says what it does to `reporter`, each bar as a detail, which
        // must outlive it.
        EmaCross(RobotContext context, Reporter& reporter, InstrumentId instrument, Quantity<> qty, std::string_view bars, std::size_t fast, std::size_t slow,
                 AggregationSource source = AggregationSource::External);

        // The bar type it trades on, as "BTCUSDT-LINEAR.BYBIT-1-MINUTE-LAST-EXTERNAL".
        [[nodiscard]]
        std::string_view bar_type() const noexcept {
            return _bar_type;
        }

    protected:
        void on_start() override;
        void on_stop() override;
        void on_bar(const Bar& bar) override;
        void on_order_event(const Order& order, const OrderEvent& event) override;
        void on_position(const Position& position) override;

    private:
        // Trades to a position of `direction` times the quantity: 1 long, -1 short.
        void hold(int direction);
        void report(const OrderResult& result);

        Reporter& _reporter;
        InstrumentId _instrument;
        Quantity<> _wanted_qty;
        Quantity<> _qty{0, 0}; // at the instrument's size step, once started
        std::string _bar_type;
        std::size_t _fast_period;
        std::size_t _slow_period;
        indicator::Ema* _fast = nullptr;
        indicator::Ema* _slow = nullptr;
        std::optional<bool> _above; // where the fast average was, at the last bar
    };

    // EmaCross as the robot offers it, "emacross". Everything it is made with is an option of
    // its own: --instrument, the program's by default, --qty, --bars, --venue-bars for the
    // venue's own bars instead of those built from the trades, and its periods, --fast and
    // --slow, bars each, the slow longer than the fast. It asks for risk limits of its size:
    // an order flips the position at most, and a few a minute.
    [[nodiscard]]
    StrategyFactory ema_cross_factory();
}
