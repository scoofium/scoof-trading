#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <variant>
#include <vector>

#include "QuoteTick.h"
#include "TradeTick.h"
#include "domain/Identifier.h"
#include "domain/Price.h"
#include "domain/Quantity.h"
#include "instrument/InstrumentSpec.h"
#include "order/LiquiditySide.h"
#include "order/OrderSide.h"
#include "order/OrderType.h"
#include "order/TimeInForce.h"
#include "sim/MatchRefusal.h"

namespace scoof::sim {
    // How the matcher fills where the data leaves it a choice.
    struct MatchingOptions final {
        // Whether a resting limit order fills on a trade at its price, as well as on one through
        // it; up to the trade's size. Off by default: a trade at the price says nothing of where
        // the order stood in the queue.
        bool fill_on_touch = false;
        // Ticks a market order pays beyond the top of the book, for the levels its size would
        // take: the book is not known past the top. A marketable limit order pays them too, up
        // to its price.
        std::uint32_t slippage_ticks = 0;
    };

    // An order as the matcher works it: what of it is still to fill, at what terms.
    struct WorkingOrder final {
        ClientOrderId id;
        OrderSide side = OrderSide::Buy;
        OrderType type = OrderType::Market;
        Quantity<> leaves;
        std::optional<Price<>> price{};
        std::optional<Price<>> trigger_price{};
        TimeInForce time_in_force = TimeInForce::GoodTillCancel;
        bool post_only = false;
        bool triggered = false; // a stop order working as a market or limit order
    };

    // Part or all of an order traded.
    struct MatchFill final {
        ClientOrderId id;
        Quantity<> quantity;
        Price<> price;
        LiquiditySide liquidity = LiquiditySide::Taker;
    };

    // A stop order's trigger price was reached.
    struct MatchTrigger final {
        ClientOrderId id;
    };

    // What an immediate-or-cancel or fill-or-kill order could not fill at once, canceled.
    struct MatchCancel final {
        ClientOrderId id;
    };

    using MatchEvent = std::variant<MatchFill, MatchTrigger, MatchCancel>;

    // Works the orders of one instrument against its top of book and its trades, as a venue
    // would, from what level-one data shows:
    //
    // - A market order takes the best price on the other side, the ask for a buy, the bid for a
    //   sell, with MatchingOptions::slippage_ticks, all of it at once; the last trade's price
    //   stands in for a side with no quote. On a trade, a taker pays no better than the trade,
    //   than which a quote not yet updated may show better.
    // - A limit order that can trade at once does so, there, as a taker, all of it; a post-only
    //   one is refused instead. The rest rests, unless immediate-or-cancel or fill-or-kill, which
    //   cancel it. A resting order fills whole at its price, as a maker, once the other side of
    //   the book reaches it, or a trade goes through it; on a trade at it, with fill_on_touch.
    // - A stop order rests until the market reaches its trigger: the ask or a trade at or above
    //   it for a buy, the bid or a trade at or below it for a sell. It then works as a market or
    //   limit order. One whose trigger the market has reached already is refused.
    //
    // Orders are worked in the order they came, without a queue: every order the market reaches
    // fills. Prices and sizes must be at the instrument's precisions; the market's are taken at
    // them. What happens comes out as MatchEvents, in order, appended to `out`. Not thread-safe.
    class OrderMatcher final {
    public:
        explicit OrderMatcher(const InstrumentSpec& spec, MatchingOptions options = {}) noexcept:
            _spec(spec),
            _options(options) {}

        // ---- Market -------------------------------------------------------------------------

        void on_quote(const QuoteTick& quote, std::vector<MatchEvent>& out);
        void on_trade(const TradeTick& trade, std::vector<MatchEvent>& out);

        [[nodiscard]]
        std::optional<Price<>> bid() const noexcept {
            return _bid;
        }

        [[nodiscard]]
        std::optional<Price<>> ask() const noexcept {
            return _ask;
        }

        [[nodiscard]]
        std::optional<Price<>> last() const noexcept {
            return _last;
        }

        // ---- Orders -------------------------------------------------------------------------

        // Takes `order`, filling what it can at once and resting the rest, as above; or says why
        // it refuses it. An order it takes may still be canceled at once, in `out`.
        std::expected<void, MatchRefusal> add(WorkingOrder order, std::vector<MatchEvent>& out);

        // New terms for a working order: what is left to fill, its price, its trigger price, those
        // given. One the market then reaches trades at once, as when added; a post-only one, or a
        // stop whose trigger it reaches, is refused instead, and keeps its terms.
        std::expected<void, MatchRefusal> modify(const ClientOrderId& id, std::optional<Quantity<>> leaves, std::optional<Price<>> price,
                                                std::optional<Price<>> trigger_price, std::vector<MatchEvent>& out);

        // Takes a working order off; false if there is none of that id.
        bool cancel(const ClientOrderId& id);

        [[nodiscard]]
        const WorkingOrder* find(const ClientOrderId& id) const;

        // Orders working.
        [[nodiscard]]
        std::size_t size() const noexcept {
            return _orders.size();
        }

        [[nodiscard]]
        const InstrumentSpec& spec() const noexcept {
            return _spec;
        }

    private:
        // What the market did: a new top of book, or a trade.
        struct Tick final {
            std::optional<Price<>> trade{};
            std::optional<Quantity<>> trade_size{};
        };

        // Works `order`, active (not a stop waiting for its trigger), on `tick`: fills what is
        // marketable; true if it is done with, false if it rests.
        bool execute(WorkingOrder& order, const Tick& tick, std::vector<MatchEvent>& out) const;

        // Works the resting orders against what the market did.
        void on_market(const Tick& tick, std::vector<MatchEvent>& out);

        // Whether a resting limit `order` fills on `tick`, and how much of it.
        [[nodiscard]]
        std::optional<Quantity<>> resting_fill(const WorkingOrder& order, const Tick& tick) const;

        // Whether the stop `order`'s trigger is reached, by `tick` or the book.
        [[nodiscard]]
        bool reached(const WorkingOrder& order, const Tick& tick) const;

        // The price a taker on `side` trades at on `tick`, the slippage aside: the other side's
        // best, else the last trade's; on a trade, no better than it, which a stale quote may be.
        [[nodiscard]]
        std::optional<Price<>> touch(OrderSide side, const Tick& tick) const;

        // touch() with the slippage, up to `limit` if given.
        [[nodiscard]]
        std::optional<Price<>> taker_price(OrderSide side, const Tick& tick, std::optional<Price<>> limit) const;

        // Whether a limit order on `side` at `price` can trade on `tick`.
        [[nodiscard]]
        bool marketable(OrderSide side, Price<> price, const Tick& tick) const;

        [[nodiscard]]
        bool active(const WorkingOrder& order) const noexcept {
            return !has_trigger(order.type) || order.triggered;
        }

        // `price` at the instrument's precision, rounded if finer.
        [[nodiscard]]
        std::optional<Price<>> at_precision(Price<> price) const noexcept;

        InstrumentSpec _spec;
        MatchingOptions _options;
        std::optional<Price<>> _bid;
        std::optional<Price<>> _ask;
        std::optional<Price<>> _last;
        std::vector<WorkingOrder> _orders; // in the order they came
    };
}
