#include "sim/matching/OrderMatcher.h"

#include <algorithm>
#include <utility>

#include "model/book/BookError.h"
#include "model/book/BookSide.h"
#include "tools/Overloaded.h"
#include "tools/decimal/FixedValue.h"

namespace scoof::sim {
    namespace {
        bool is_buy(const OrderSide side) noexcept {
            return side == OrderSide::Buy;
        }

        // Whether a trade by `aggressor` took from the side an order of `side` rests on: a
        // seller's from the bids, a buyer's from the asks; one that does not say, from either.
        bool takes_from(const AggressorSide aggressor, const OrderSide side) noexcept {
            return aggressor == AggressorSide::NoAggressor || (aggressor == AggressorSide::Seller) == is_buy(side);
        }
    }

    void OrderMatcher::on_quote(const QuoteTick& quote, std::vector<MatchEvent>& out) {
        _bid = at_precision(quote.bid());
        _ask = at_precision(quote.ask());
        _bid_size = rescale(quote.bid_size(), _spec.size_precision());
        _ask_size = rescale(quote.ask_size(), _spec.size_precision());
        settle();
        on_market(Tick{}, out);
    }

    void OrderMatcher::on_trade(const TradeTick& trade, std::vector<MatchEvent>& out) {
        const auto price = at_precision(trade.price());
        // A trade at no price, or of nothing, is none the market made: a gap in the data, which
        // would else be a price every resting buy fills at and every sell stop is reached by.
        if (!price || price->raw() <= 0 || trade.size().raw() == 0) {
            return;
        }
        _last = price;
        on_market(Tick{.trade = price, .trade_size = rescale(trade.size(), _spec.size_precision()), .aggressor = trade.aggressor()}, out);
    }

    void OrderMatcher::on_book(const OrderBookDeltas& deltas) {
        if (!_book) {
            _book.emplace(_spec);
        }
        if (const auto applied = _book->apply(deltas); !applied) {
            if (applied.error() != BookError::Stale) {
                _book.reset(); // not this instrument's book as the matcher keeps it: the quotes will do
            }
            return;
        }
        settle();
    }

    std::expected<void, MatchRefusal> OrderMatcher::add(WorkingOrder order, std::vector<MatchEvent>& out) {
        if (order.leaves.raw() == 0) {
            return std::unexpected(MatchRefusal::nothing_to_fill);
        }
        if (find(order.id) != nullptr) {
            return std::unexpected(MatchRefusal::duplicate_id);
        }
        // What the market now says against the order in its state, if anything does.
        const std::optional<MatchRefusal> refused = std::visit(Overloaded{
            [&](const WorkingOrder::Waiting& waiting) {
                return reached(order.side, waiting.trigger, Tick{}) ? std::optional(MatchRefusal::trigger_reached) : std::nullopt;
            },
            [&](const WorkingOrder::Taking&) {
                return touch(order.side, Tick{}) ? std::nullopt : std::optional(MatchRefusal::no_market);
            },
            [&](const WorkingOrder::Resting& resting) {
                return resting.post_only && marketable(order.side, resting.price, Tick{}) ? std::optional(MatchRefusal::would_take_liquidity) : std::nullopt;
            },
        }, order.state);
        if (refused) {
            return std::unexpected(*refused);
        }
        // A stop waits, and is no more than kept; the others trade what they can at once.
        if (!execute(order, Tick{}, out)) {
            seat(order);
            _orders.push_back(std::move(order));
        }
        return {};
    }

    std::expected<void, MatchRefusal> OrderMatcher::modify(const ClientOrderId& id, const std::optional<Quantity> leaves, const std::optional<Price> price,
                                                          const std::optional<Price> trigger_price, std::vector<MatchEvent>& out) {
        const auto it = std::ranges::find(_orders, id, &WorkingOrder::id);
        if (it == _orders.end()) {
            return std::unexpected(MatchRefusal::unknown_order);
        }
        WorkingOrder changed = *it;
        // An order that grows, or moves to another price, gives up its place in the queue.
        bool reseated = false;
        if (leaves) {
            if (leaves->raw() == 0) {
                return std::unexpected(MatchRefusal::nothing_to_fill);
            }
            reseated = *leaves > changed.leaves;
            changed.leaves = *leaves;
        }
        auto* waiting = std::get_if<WorkingOrder::Waiting>(&changed.state);
        auto* resting = std::get_if<WorkingOrder::Resting>(&changed.state);
        if (price) {
            // A price only for an order that has one, now or once triggered.
            if (resting != nullptr) {
                reseated = reseated || *price != resting->price;
                resting->price = *price;
            } else if (waiting != nullptr && waiting->limit) {
                waiting->limit = price;
            } else {
                return std::unexpected(MatchRefusal::prices_unfit);
            }
        }
        if (trigger_price) {
            // A trigger price only for a stop still waiting for its trigger.
            if (waiting == nullptr) {
                return std::unexpected(MatchRefusal::prices_unfit);
            }
            waiting->trigger = *trigger_price;
        }
        if (waiting != nullptr) {
            if (reached(changed.side, waiting->trigger, Tick{})) {
                return std::unexpected(MatchRefusal::trigger_reached);
            }
            *it = std::move(changed);
            return {};
        }
        if (resting != nullptr && marketable(changed.side, resting->price, Tick{})) {
            if (resting->post_only) {
                return std::unexpected(MatchRefusal::would_take_liquidity);
            }
            out.push_back(MatchFill{.id = changed.id, .quantity = changed.leaves, .price = *taker_price(changed.side, Tick{}, resting->price), .liquidity = LiquiditySide::Taker});
            _orders.erase(it);
            return {};
        }
        if (reseated) {
            seat(changed);
        }
        *it = std::move(changed);
        return {};
    }

    bool OrderMatcher::cancel(const ClientOrderId& id) {
        return std::erase_if(_orders, [&](const WorkingOrder& order) { return order.id == id; }) != 0;
    }

    const WorkingOrder* OrderMatcher::find(const ClientOrderId& id) const {
        const auto it = std::ranges::find(_orders, id, &WorkingOrder::id);
        return it == _orders.end() ? nullptr : &*it;
    }

    bool OrderMatcher::execute(const WorkingOrder& order, const Tick& tick, std::vector<MatchEvent>& out) const {
        return std::visit(Overloaded{
            [](const WorkingOrder::Waiting&) {
                return false; // never executed: it waits
            },
            [&](const WorkingOrder::Taking&) {
                // A market order, or a stop market one triggered: there is a market, or it waits for one.
                const auto price = taker_price(order.side, tick, std::nullopt);
                if (!price) {
                    return false;
                }
                out.push_back(MatchFill{.id = order.id, .quantity = order.leaves, .price = *price, .liquidity = LiquiditySide::Taker});
                return true;
            },
            [&](const WorkingOrder::Resting& resting) {
                if (marketable(order.side, resting.price, tick)) {
                    if (resting.post_only) {
                        out.push_back(MatchCancel{.id = order.id}); // a stop limit triggered into the market
                        return true;
                    }
                    out.push_back(MatchFill{.id = order.id, .quantity = order.leaves, .price = *taker_price(order.side, tick, resting.price),
                                            .liquidity = LiquiditySide::Taker});
                    return true;
                }
                if (order.time_in_force != TimeInForce::GoodTillCancel) {
                    out.push_back(MatchCancel{.id = order.id});
                    return true;
                }
                return false;
            },
        }, order.state);
    }

    void OrderMatcher::on_market(const Tick& tick, std::vector<MatchEvent>& out) {
        if (_orders.empty()) {
            return; // most of the market's ticks, of a strategy with an order now and then
        }
        // Rebuilt from what they were, so that what an order does never disturbs the loop; in
        // the same two vectors every time, so that neither is allocated again.
        _worked.clear();
        std::swap(_worked, _orders);
        FixedValue given = 0; // of a trade at their price, to the resting orders so far
        for (auto& order: _worked) {
            if (work(order, tick, given, out)) {
                _orders.push_back(std::move(order));
            }
        }
    }

    bool OrderMatcher::work(WorkingOrder& order, const Tick& tick, FixedValue& given, std::vector<MatchEvent>& out) const {
        return std::visit(Overloaded{
            // Taken by value: once triggered, the order's state is replaced, and this with it.
            [&](const WorkingOrder::Waiting waiting) {
                if (!reached(order.side, waiting.trigger, tick)) {
                    return true;
                }
                // Triggered: from now on a limit order at its limit, or a market order.
                if (waiting.limit) {
                    order.state = WorkingOrder::Resting{.price = *waiting.limit, .post_only = waiting.post_only};
                } else {
                    order.state = WorkingOrder::Taking{};
                }
                out.push_back(MatchTrigger{.id = order.id});
                if (execute(order, tick, out)) {
                    return false;
                }
                seat(order);
                return true;
            },
            [&](const WorkingOrder::Taking&) {
                // Waiting for a market to take: there is one whenever a trigger is reached, so
                // this is only for safety's sake.
                return !execute(order, tick, out);
            },
            [&](WorkingOrder::Resting& resting) {
                const auto filled = resting_fill(order, resting, tick, given);
                if (!filled) {
                    return true;
                }
                out.push_back(MatchFill{.id = order.id, .quantity = *filled, .price = resting.price, .liquidity = LiquiditySide::Maker});
                order.leaves = order.leaves - *filled;
                return order.leaves.raw() != 0;
            },
        }, order.state);
    }

    std::optional<Quantity> OrderMatcher::resting_fill(const WorkingOrder& order, WorkingOrder::Resting& resting, const Tick& tick, FixedValue& given) const {
        const Price limit = resting.price;
        const bool buy = is_buy(order.side);
        if (tick.trade) {
            const Price trade = *tick.trade;
            if (buy ? trade < limit : trade > limit) {
                return order.leaves;
            }
            if (trade != limit || !tick.trade_size || tick.trade_size->raw() == 0) {
                return std::nullopt;
            }
            if (_options.touch == TouchFill::Never || !takes_from(tick.aggressor, order.side)) {
                return std::nullopt;
            }
            const FixedValue size = tick.trade_size->raw();
            if (_options.touch == TouchFill::Always) {
                // First in the queue, but of one trade: what the orders before it at the price
                // had of it is not there for this one.
                const FixedValue fill = std::min(order.leaves.raw(), size > given ? size - given : 0);
                if (fill == 0) {
                    return std::nullopt;
                }
                given += fill;
                return Quantity(fill, order.leaves.precision());
            }
            if (!resting.ahead) {
                return std::nullopt;
            }
            // The trade takes what is ahead first; of what it has left, the orders that came
            // before this one at the price had theirs.
            const FixedValue passed = std::min(resting.ahead->raw(), size);
            resting.ahead = Quantity(resting.ahead->raw() - passed, resting.ahead->precision());
            const FixedValue left = size - passed;
            const FixedValue fill = std::min(order.leaves.raw(), left > given ? left - given : 0);
            if (fill == 0) {
                return std::nullopt;
            }
            given += fill;
            return Quantity(fill, order.leaves.precision());
        }
        const auto other = buy ? _ask : _bid;
        if (other && (buy ? *other <= limit : *other >= limit)) {
            return order.leaves;
        }
        return std::nullopt;
    }

    std::optional<Quantity> OrderMatcher::shown_at(const OrderSide side, const Price price) const {
        const bool buy = is_buy(side);
        if (_book && !_book->empty()) {
            const BookSide resting = buy ? BookSide::Bid : BookSide::Ask;
            const Quantity size = _book->size_at(resting, price);
            if (size.raw() != 0) {
                return size;
            }
            // No level there. Between the levels the book has, or before its best, that is a
            // price nothing rests at; past its last, one the book does not reach, a recorded
            // book being as deep as its snapshot was.
            const std::size_t levels = _book->levels(resting);
            const auto last = levels != 0 ? _book->level(resting, levels - 1) : std::nullopt;
            if (!last || (buy ? price < last->price : price > last->price)) {
                return std::nullopt;
            }
            return size;
        }
        const auto best = buy ? _bid : _ask;
        const auto size = buy ? _bid_size : _ask_size;
        if (!best) {
            return std::nullopt;
        }
        if (price == *best) {
            return size;
        }
        if (buy ? price > *best : price < *best) {
            return Quantity(0, _spec.size_precision()); // alone at a new best
        }
        return std::nullopt; // deeper than the quotes tell
    }

    void OrderMatcher::seat(WorkingOrder& order) const {
        if (auto* resting = std::get_if<WorkingOrder::Resting>(&order.state)) {
            resting->ahead = shown_at(order.side, resting->price);
        }
    }

    void OrderMatcher::settle() {
        for (WorkingOrder& order: _orders) {
            auto* resting = std::get_if<WorkingOrder::Resting>(&order.state);
            if (resting == nullptr) {
                continue;
            }
            const auto shown = shown_at(order.side, resting->price);
            if (!shown) {
                continue;
            }
            // Joining what its price first shows; thereafter no further back than all it shows.
            if (!resting->ahead || *shown < *resting->ahead) {
                resting->ahead = shown;
            }
        }
    }

    bool OrderMatcher::reached(const OrderSide side, const Price trigger, const Tick& tick) const {
        const bool buy = is_buy(side);
        if (tick.trade) {
            return buy ? *tick.trade >= trigger : *tick.trade <= trigger;
        }
        const auto price = touch(side, tick);
        return price && (buy ? *price >= trigger : *price <= trigger);
    }

    std::optional<Price> OrderMatcher::touch(const OrderSide side, const Tick& tick) const {
        const bool buy = is_buy(side);
        const auto best = (buy ? _ask : _bid) ? (buy ? _ask : _bid) : _last;
        if (!tick.trade || !best) {
            return best;
        }
        return buy ? std::max(*best, *tick.trade) : std::min(*best, *tick.trade);
    }

    std::optional<Price> OrderMatcher::taker_price(const OrderSide side, const Tick& tick, const std::optional<Price> limit) const {
        auto price = touch(side, tick);
        if (!price) {
            return std::nullopt;
        }
        const bool buy = is_buy(side);
        if (_options.slippage_ticks != 0) {
            const auto slip = checked_mul(_spec.price_increment(), _options.slippage_ticks);
            const auto moved = slip ? (buy ? checked_add(*price, *slip) : checked_sub(*price, *slip)) : std::nullopt;
            if (moved) {
                price = moved;
            }
        }
        if (limit && (buy ? *price > *limit : *price < *limit)) {
            price = limit;
        }
        return price;
    }

    bool OrderMatcher::marketable(const OrderSide side, const Price price, const Tick& tick) const {
        const auto best = touch(side, tick);
        return best && (is_buy(side) ? *best <= price : *best >= price);
    }

    std::optional<Price> OrderMatcher::at_precision(const Price price) const noexcept {
        return rescale(price, _spec.price_precision());
    }
}
