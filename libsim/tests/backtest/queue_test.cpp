// A backtest with a replayed order book and the matcher's queue: that a strategy's resting order
// waits its turn behind what the book showed at its price.

#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "model/book/BookSide.h"
#include "model/book/OrderBookDelta.h"
#include "model/book/OrderBookDeltas.h"
#include "model/domain/Money.h"
#include "model/domain/Price.h"
#include "model/domain/Quantity.h"
#include "model/order/LiquiditySide.h"
#include "model/order/OrderSide.h"
#include "model/tick/AggressorSide.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"
#include "sim/backtest/Backtest.h"
#include "sim/matching/TouchFill.h"
#include "support/sim_test_support.h"

namespace {
    using scoof::AggressorSide;
    using scoof::BookSide;
    using scoof::Money;
    using scoof::OrderBookDelta;
    using scoof::OrderBookDeltas;
    using scoof::OrderSide;
    using scoof::Price;
    using scoof::Quantity;
    using scoof::QuoteTick;
    using scoof::TradeTick;
    using scoof::sim::TouchFill;
    using scoof::sim::test::BTC_PERPETUAL;
    using scoof::sim::test::btc;
    using scoof::sim::test::usdt;
    using namespace std::chrono_literals;

    using Backtest = scoof::sim::Backtest<QuoteTick, TradeTick, OrderBookDeltas>;

    // Bids 1.000 at the best bid of the first quote it sees, and waits.
    class JoinTheBid final: public Backtest::Strategy {
    public:
        explicit JoinTheBid(const Backtest::Context context):
            Strategy("join", context) {}

    protected:
        void on_start() override {
            subscribe<QuoteTick>(BTC_PERPETUAL);
        }

        void on_quote(const QuoteTick& quote) override {
            if (!_placed) {
                _placed = true;
                static_cast<void>(limit(btc(), OrderSide::Buy, Quantity<>(1000, 3), quote.bid()));
            }
        }

    private:
        bool _placed = false;
    };

    // A sell of `size` thousandths into the bid of 65000.0, at `at`.
    Backtest::Data sold(const std::uint64_t size, const std::chrono::milliseconds at) {
        return *TradeTick::from(btc(), Price<>(650000, 1), Quantity<>(size, 3), AggressorSide::Seller, std::to_string(at.count()), at, at);
    }

    // The book at one second, 5.000 bid at 65000.0 and as much offered at 65000.5, the quote of
    // its top, and then sells into the bid of 3.000, 3.000 and 2.000, a second apart.
    std::vector<Backtest::Data> book_then_selling() {
        return {
            *OrderBookDeltas::from(btc(), 1, 3,
                                   {OrderBookDelta::update(BookSide::Bid, Price<>(650000, 1), Quantity<>(5000, 3)),
                                    OrderBookDelta::update(BookSide::Ask, Price<>(650005, 1), Quantity<>(5000, 3))},
                                   true, 1, 1s, 1s),
            QuoteTick::from(btc(), scoof::Price<>(650000, 1), scoof::Price<>(650005, 1), scoof::Quantity<>(5000, 3), scoof::Quantity<>(5000, 3), 1s, 1s).value(),
            sold(3000, 2s),
            sold(3000, 3s),
            sold(2000, 4s),
        };
    }

    scoof::sim::BacktestResult run(const TouchFill touch) {
        Backtest backtest(scoof::sim::test::instruments());
        backtest.add_venue("BYBIT", {.matching = {.touch = touch}, .deposits = {{.currency = usdt(), .amount = Money<>(100000, 0)}}});
        backtest.add_data(book_then_selling());
        backtest.add_strategy(std::make_unique<JoinTheBid>(backtest.context()));
        return backtest.run();
    }
}

TEST(BacktestQueue, ARestingOrderWaitsBehindWhatTheBookShowedAtItsPrice) {
    const auto result = run(TouchFill::Queue);
    // Five ahead of it: the first sale of three goes to them, the second fills it one of the
    // one it had left over, and that is all of it.
    ASSERT_EQ(result.fills.size(), 1u);
    EXPECT_EQ(result.fills[0].side, OrderSide::Buy);
    EXPECT_EQ(result.fills[0].last_quantity, Quantity<>(1000, 3));
    EXPECT_EQ(result.fills[0].last_price, Price<>(650000, 1));
    EXPECT_EQ(result.fills[0].liquidity_side, scoof::LiquiditySide::Maker);
    EXPECT_EQ(result.fills[0].ts_venue, 3s);
}

TEST(BacktestQueue, ATradeAndTheBookUpdateThatShowsItAtOneTimeMoveTheOrderUpOnce) {
    // The sale of 3.000 at two seconds, and at that time the book with the bid three smaller
    // for it. The trades are the source added first, so the sale comes first, and the update
    // finds the order where the sale left it: two ahead, not, counted twice, none.
    Backtest backtest(scoof::sim::test::instruments());
    backtest.add_venue("BYBIT", {.matching = {.touch = TouchFill::Queue}, .deposits = {{.currency = usdt(), .amount = Money<>(100000, 0)}}});
    backtest.add_data({sold(3000, 2s), sold(2500, 3s)});
    backtest.add_data({
        *OrderBookDeltas::from(btc(), 1, 3,
                               {OrderBookDelta::update(BookSide::Bid, Price<>(650000, 1), Quantity<>(5000, 3)),
                                OrderBookDelta::update(BookSide::Ask, Price<>(650005, 1), Quantity<>(5000, 3))},
                               true, 1, 1s, 1s),
        QuoteTick::from(btc(), scoof::Price<>(650000, 1), scoof::Price<>(650005, 1), scoof::Quantity<>(5000, 3), scoof::Quantity<>(5000, 3), 1s, 1s).value(),
        *OrderBookDeltas::from(btc(), 1, 3, {OrderBookDelta::update(BookSide::Bid, Price<>(650000, 1), Quantity<>(2000, 3))}, false, 2, 2s, 2s),
    });
    backtest.add_strategy(std::make_unique<JoinTheBid>(backtest.context()));
    const auto result = backtest.run();

    // The second sale, of 2.500, has two ahead of the order to fill first, and half of one left.
    ASSERT_EQ(result.fills.size(), 1u);
    EXPECT_EQ(result.fills[0].last_quantity, Quantity<>(500, 3));
    EXPECT_EQ(result.fills[0].ts_venue, 3s);
}

TEST(BacktestQueue, WithoutTheQueueItIsNeverFilledOnATouchOrAtOnce) {
    // Never: nothing trades through its price, so it is left.
    EXPECT_TRUE(run(TouchFill::Never).fills.empty());
    // Always: the first sale fills it, as if nothing had stood ahead.
    const auto first = run(TouchFill::Always);
    ASSERT_EQ(first.fills.size(), 1u);
    EXPECT_EQ(first.fills[0].ts_venue, 2s);
}
