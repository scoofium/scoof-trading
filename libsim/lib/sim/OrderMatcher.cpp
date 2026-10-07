#include "sim/OrderMatcher.h"

#include <algorithm>
#include <utility>

namespace scoof::sim {
    namespace {
        bool is_buy(const OrderSide side) noexcept {
            return side == OrderSide::Buy;
        }
    }

    void OrderMatcher::on_quote(const QuoteTick& quote, std::vector<MatchEvent>& out) {
        _bid = at_precision(quote.bid());
        _ask = at_precision(quote.ask());
        on_market(Tick{}, out);
    }

    void OrderMatcher::on_trade(const TradeTick& trade, std::vector<MatchEvent>& out) {
        const auto price = at_precision(trade.price());
        if (!price) {
            return;
        }
        _last = price;
        on_market(Tick{.trade = price, .trade_size = rescale(trade.size(), _spec.size_precision())}, out);
    }

    std::expected<void, std::string> OrderMatcher::add(WorkingOrder order, std::vector<MatchEvent>& out) {
        if (order.leaves.raw() == 0) {
            return std::unexpected("nothing to fill");
        }
        if (has_price(order.type) != order.price.has_value() || has_trigger(order.type) != order.trigger_price.has_value()) {
            return std::unexpected("prices do not fit the order type");
        }
        if (find(order.id) != nullptr) {
            return std::unexpected("an order of that id is working");
        }
        if (!active(order)) {
            if (reached(order, Tick{})) {
                return std::unexpected("the trigger price is reached already");
            }
            _orders.push_back(std::move(order));
            return {};
        }
        if (!order.price && !touch(order.side, Tick{})) {
            return std::unexpected("no market to trade against");
        }
        if (order.price && order.post_only && marketable(order.side, *order.price, Tick{})) {
            return std::unexpected("a post-only order would take liquidity");
        }
        if (!execute(order, Tick{}, out)) {
            _orders.push_back(std::move(order));
        }
        return {};
    }

    std::expected<void, std::string> OrderMatcher::modify(const ClientOrderId& id, const std::optional<Quantity<>> leaves, const std::optional<Price<>> price,
                                                          const std::optional<Price<>> trigger_price, std::vector<MatchEvent>& out) {
        const auto it = std::ranges::find(_orders, id, &WorkingOrder::id);
        if (it == _orders.end()) {
            return std::unexpected("no such order working");
        }
        WorkingOrder changed = *it;
        if (leaves) {
            if (leaves->raw() == 0) {
                return std::unexpected("nothing left to fill");
            }
            changed.leaves = *leaves;
        }
        if (price) {
            if (!has_price(changed.type)) {
                return std::unexpected("the order has no price");
            }
            changed.price = price;
        }
        if (trigger_price) {
            if (!has_trigger(changed.type) || changed.triggered) {
                return std::unexpected("the order has no trigger price to change");
            }
            changed.trigger_price = trigger_price;
        }
        if (!active(changed)) {
            if (reached(changed, Tick{})) {
                return std::unexpected("the trigger price is reached already");
            }
            *it = std::move(changed);
            return {};
        }
        if (changed.price && changed.post_only && marketable(changed.side, *changed.price, Tick{})) {
            return std::unexpected("a post-only order would take liquidity");
        }
        if (changed.price && marketable(changed.side, *changed.price, Tick{})) {
            out.push_back(MatchFill{.id = changed.id, .quantity = changed.leaves, .price = *taker_price(changed.side, Tick{}, changed.price), .liquidity = LiquiditySide::Taker});
            _orders.erase(it);
            return {};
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

    bool OrderMatcher::execute(WorkingOrder& order, const Tick& tick, std::vector<MatchEvent>& out) const {
        if (!order.price) {
            // A market order, or a stop market one triggered: there is a market, or it waits for one.
            const auto price = taker_price(order.side, tick, std::nullopt);
            if (!price) {
                return false;
            }
            out.push_back(MatchFill{.id = order.id, .quantity = order.leaves, .price = *price, .liquidity = LiquiditySide::Taker});
            return true;
        }
        if (marketable(order.side, *order.price, tick)) {
            if (order.post_only) {
                out.push_back(MatchCancel{.id = order.id}); // a stop limit triggered into the market
                return true;
            }
            out.push_back(MatchFill{.id = order.id, .quantity = order.leaves, .price = *taker_price(order.side, tick, order.price), .liquidity = LiquiditySide::Taker});
            return true;
        }
        if (order.time_in_force != TimeInForce::GoodTillCancel) {
            out.push_back(MatchCancel{.id = order.id});
            return true;
        }
        return false;
    }

    void OrderMatcher::on_market(const Tick& tick, std::vector<MatchEvent>& out) {
        // Rebuilt from a moved copy, so that what an order does never disturbs the loop.
        auto orders = std::move(_orders);
        _orders.clear();
        for (auto& order: orders) {
            if (!active(order)) {
                if (!reached(order, tick)) {
                    _orders.push_back(std::move(order));
                    continue;
                }
                order.triggered = true;
                out.push_back(MatchTrigger{.id = order.id});
                if (!execute(order, tick, out)) {
                    _orders.push_back(std::move(order));
                }
                continue;
            }
            const auto filled = resting_fill(order, tick);
            if (!filled) {
                _orders.push_back(std::move(order));
                continue;
            }
            out.push_back(MatchFill{.id = order.id, .quantity = *filled, .price = *order.price, .liquidity = LiquiditySide::Maker});
            order.leaves = order.leaves - *filled;
            if (order.leaves.raw() != 0) {
                _orders.push_back(std::move(order));
            }
        }
    }

    std::optional<Quantity<>> OrderMatcher::resting_fill(const WorkingOrder& order, const Tick& tick) const {
        if (!order.price) {
            return std::nullopt; // a triggered stop market order, waiting for a market
        }
        const Price<> limit = *order.price;
        const bool buy = is_buy(order.side);
        if (tick.trade) {
            const Price<> trade = *tick.trade;
            if (buy ? trade < limit : trade > limit) {
                return order.leaves;
            }
            if (trade == limit && _options.fill_on_touch && tick.trade_size && tick.trade_size->raw() != 0) {
                return std::min(order.leaves, *tick.trade_size);
            }
            return std::nullopt;
        }
        const auto other = buy ? _ask : _bid;
        if (other && (buy ? *other <= limit : *other >= limit)) {
            return order.leaves;
        }
        return std::nullopt;
    }

    bool OrderMatcher::reached(const WorkingOrder& order, const Tick& tick) const {
        const Price<> trigger = *order.trigger_price;
        const bool buy = is_buy(order.side);
        if (tick.trade) {
            return buy ? *tick.trade >= trigger : *tick.trade <= trigger;
        }
        const auto price = touch(order.side, tick);
        return price && (buy ? *price >= trigger : *price <= trigger);
    }

    std::optional<Price<>> OrderMatcher::touch(const OrderSide side, const Tick& tick) const {
        const bool buy = is_buy(side);
        const auto best = (buy ? _ask : _bid) ? (buy ? _ask : _bid) : _last;
        if (!tick.trade || !best) {
            return best;
        }
        return buy ? std::max(*best, *tick.trade) : std::min(*best, *tick.trade);
    }

    std::optional<Price<>> OrderMatcher::taker_price(const OrderSide side, const Tick& tick, const std::optional<Price<>> limit) const {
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

    bool OrderMatcher::marketable(const OrderSide side, const Price<> price, const Tick& tick) const {
        const auto best = touch(side, tick);
        return best && (is_buy(side) ? *best <= price : *best >= price);
    }

    std::optional<Price<>> OrderMatcher::at_precision(const Price<> price) const noexcept {
        return rescale(price, _spec.price_precision());
    }
}
