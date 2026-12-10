#pragma once

#include <cstddef>
#include <expected>
#include <optional>
#include <variant>
#include <vector>

#include "model/book/OrderBook.h"
#include "model/book/OrderBookDeltas.h"
#include "model/domain/Identifier.h"
#include "model/domain/Price.h"
#include "model/domain/Quantity.h"
#include "model/instrument/InstrumentSpec.h"
#include "model/order/OrderSide.h"
#include "model/tick/AggressorSide.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"
#include "sim/matching/MatchCancel.h"
#include "sim/matching/MatchFill.h"
#include "sim/matching/MatchRefusal.h"
#include "sim/matching/MatchTrigger.h"
#include "sim/matching/MatchingOptions.h"
#include "sim/matching/TouchFill.h"
#include "sim/matching/WorkingOrder.h"
#include "tools/decimal/FixedValue.h"

namespace scoof::sim {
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
    //   the book reaches it, or a trade goes through it; on a trade at it, as
    //   MatchingOptions::touch says.
    // - A stop order rests until the market reaches its trigger: the ask or a trade at or above
    //   it for a buy, the bid or a trade at or below it for a sell. It then works as a market or
    //   limit order. One whose trigger the market has reached already is refused.
    //
    // With TouchFill::Queue an order has a place in the queue at its price. Coming to rest, it
    // joins the back of what the price shows then: the size of its level in the order book, if
    // the matcher is given one (on_book()), else of the quote, if its price is the best; a price
    // better than the best shows nothing, and it stands first, as at one between the book's
    // levels. A price the market has not shown yet, behind the best of the quotes or past the
    // last level of the book, which is only as deep as it was recorded, has a queue unknown
    // until it does, and fills only as with TouchFill::Never till then.
    // A trade at the price, by an aggressor of the other side, moves it up by the trade's size,
    // and what the trade has left after the queue fills it, in part if need be; orders of one
    // price are filled in the order they came. What is ahead is never more than the price shows
    // now, so orders canceled ahead of it move it up once the level is smaller than its place.
    // An order that changes its price, or grows, joins the back again.
    //
    // Orders are worked in the order they came: every order the market reaches fills. Prices
    // and sizes must be at the instrument's precisions; the market's are taken at them, and a
    // trade of no price, or of no size, is left out, as none the market made. What
    // happens comes out as MatchEvents, in order, appended to `out`. Of one thread, its
    // venue's.
    class OrderMatcher final {
    public:
        explicit OrderMatcher(const InstrumentSpec& spec, MatchingOptions options = {}) noexcept:
            _spec(spec),
            _options(options) {}

        // ---- Market -------------------------------------------------------------------------

        void on_quote(const QuoteTick& quote, std::vector<MatchEvent>& out);
        void on_trade(const TradeTick& trade, std::vector<MatchEvent>& out);

        // The order book's updates, for the queues: what each price shows. It fills nothing by
        // itself: the quotes of the book's top do that. An update the book refuses, as out of
        // turn, is left out; one at other precisions ends the book's use.
        void on_book(const OrderBookDeltas& deltas);

        [[nodiscard]]
        std::optional<Price> bid() const noexcept {
            return _bid;
        }

        [[nodiscard]]
        std::optional<Price> ask() const noexcept {
            return _ask;
        }

        [[nodiscard]]
        std::optional<Price> last() const noexcept {
            return _last;
        }

        // ---- Orders -------------------------------------------------------------------------

        // Takes `order`, filling what it can at once and resting the rest, as above; or says why
        // it refuses it. An order it takes may still be canceled at once, in `out`.
        [[nodiscard]]
        std::expected<void, MatchRefusal> add(WorkingOrder order, std::vector<MatchEvent>& out);

        // New terms for a working order: what is left to fill, its price, its trigger price, those
        // given. One the market then reaches trades at once, as when added; a post-only one, or a
        // stop whose trigger it reaches, is refused instead, and keeps its terms.
        [[nodiscard]]
        std::expected<void, MatchRefusal> modify(const ClientOrderId& id, std::optional<Quantity> leaves, std::optional<Price> price,
                                                std::optional<Price> trigger_price, std::vector<MatchEvent>& out);

        // Takes a working order off; false if there is none of that id.
        [[nodiscard]]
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
            std::optional<Price> trade{};
            std::optional<Quantity> trade_size{};
            AggressorSide aggressor = AggressorSide::NoAggressor;
        };

        // Works `order`, Taking or Resting (not Waiting for its trigger), on `tick`: fills what
        // is marketable; true if it is done with, false if it stays.
        bool execute(const WorkingOrder& order, const Tick& tick, std::vector<MatchEvent>& out) const;

        // Works the resting orders against what the market did.
        void on_market(const Tick& tick, std::vector<MatchEvent>& out);

        // Works `order` on `tick`, as on_market() does each in turn, by its state: a stop whose
        // trigger is reached triggered, and executed; what is marketable filled. True if it
        // stays; `given` as for resting_fill().
        [[nodiscard]]
        bool work(WorkingOrder& order, const Tick& tick, FixedValue& given, std::vector<MatchEvent>& out) const;

        // Whether `order`, `resting` at its price, fills on `tick`, and how much of it; a trade
        // at its price moves it up its queue. `given` is what of a trade at the price went to
        // the orders before it, which it adds its own to.
        [[nodiscard]]
        std::optional<Quantity> resting_fill(const WorkingOrder& order, WorkingOrder::Resting& resting, const Tick& tick, FixedValue& given) const;

        // What `price` shows on the side an order of `side` rests on: its level in the book, if
        // there is one, and nothing where the book has none within its levels; without a book,
        // the best's size if it is the best, and nothing if it betters it. Unknown for a price
        // past the book's last level, or behind the best without a book.
        [[nodiscard]]
        std::optional<Quantity> shown_at(OrderSide side, Price price) const;

        // Puts `order`, come to rest, at the back of its price's queue; nothing if it is not
        // Resting.
        void seat(WorkingOrder& order) const;

        // Takes what the market now shows into the resting orders' queues.
        void settle();

        // Whether a stop on `side` at `trigger` is reached, by `tick` or the book.
        [[nodiscard]]
        bool reached(OrderSide side, Price trigger, const Tick& tick) const;

        // The price a taker on `side` trades at on `tick`, the slippage aside: the other side's
        // best, else the last trade's; on a trade, no better than it, which a stale quote may be.
        [[nodiscard]]
        std::optional<Price> touch(OrderSide side, const Tick& tick) const;

        // touch() with the slippage, up to `limit` if given.
        [[nodiscard]]
        std::optional<Price> taker_price(OrderSide side, const Tick& tick, std::optional<Price> limit) const;

        // Whether a limit order on `side` at `price` can trade on `tick`.
        [[nodiscard]]
        bool marketable(OrderSide side, Price price, const Tick& tick) const;

        // `price` at the instrument's precision, rounded if finer.
        [[nodiscard]]
        std::optional<Price> at_precision(Price price) const noexcept;

        InstrumentSpec _spec;
        MatchingOptions _options;
        std::optional<Price> _bid;
        std::optional<Price> _ask;
        std::optional<Price> _last;
        std::optional<Quantity> _bid_size; // displayed at the best, as the last quote told
        std::optional<Quantity> _ask_size;
        std::optional<OrderBook> _book;      // if given its updates: what every price shows
        std::vector<WorkingOrder> _orders;   // in the order they came
        std::vector<WorkingOrder> _worked;   // on_market()'s, between its calls only what it left
    };
}
