#include "engine/risk/RiskEngine.h"

#include <algorithm>
#include <cstddef>
#include <variant>

#include "model/account/AccountBalance.h"
#include "model/domain/Currency.h"
#include "model/instrument/CurrencyPair.h"
#include "model/order/OrderSide.h"
#include "model/order/OrderType.h"
#include "model/position/PositionSide.h"

namespace scoof {
    namespace {
        // What `quantity` is worth at `price`, whichever its sign; nothing if too much to hold.
        [[nodiscard]]
        std::optional<Money> notional(const Price price, const Quantity quantity) noexcept {
            const auto value = checked_mul(price, quantity);
            return value ? std::optional(abs(*value)) : std::nullopt;
        }
    }

    RiskEngine::RiskEngine(ExecutionEngine& execution, const Instruments& instruments, Clock& clock, RiskConfig config, ReferencePrices prices):
        _execution(execution),
        _instruments(instruments),
        _clock(clock),
        _config(std::move(config)),
        _prices(std::move(prices)) {
        _execution.set_pre_trade_check(this);
        _listening = _execution.listen_all({.on_position = [this](const Position& position) { on_position(position); }});
    }

    RiskEngine::~RiskEngine() {
        if (_execution.pre_trade_check() == this) {
            _execution.set_pre_trade_check(nullptr);
        }
    }

    void RiskEngine::set_trading_state(const TradingState state) {
        if (state == _state) {
            return;
        }
        _state = state;
        if (_listener.on_state) {
            const auto on_state = _listener.on_state;
            on_state(state);
        }
    }

    void RiskEngine::reset() {
        _pnl.clear();
        _seen.clear();
        _submits = {};
        _modifies = {};
        _stats = {};
        _last_denial.reset();
        set_trading_state(TradingState::Active);
    }

    bool RiskEngine::allow_submit(const Order& order, const std::string_view /*owner*/) {
        return verdict(order, check_submit(order));
    }

    bool RiskEngine::allow_modify(const Order& order, const ModifyOrder& command) {
        return verdict(order, check_modify(order, command));
    }

    bool RiskEngine::RateWindow::full(const RateLimit& limit, const std::chrono::milliseconds now) {
        while (!_times.empty() && _times.front() <= now - limit.interval) {
            _times.pop_front();
        }
        return _times.size() >= limit.count;
    }

    RiskEngine::Denial RiskEngine::check_submit(const Order& order) {
        if (_state == TradingState::Halted) {
            return RiskDenial::Halted;
        }
        const Instrument* instrument = _instruments.find(order.instrument_id());
        if (instrument == nullptr) {
            return RiskDenial::UnknownInstrument;
        }
        if (_state == TradingState::Reducing && !reduces(order, order.quantity())) {
            return RiskDenial::NotReducing;
        }
        const RiskLimits& limits = limits_of(order.instrument_id());
        const auto value_at = valuation(order.instrument_id(), order.price(), order.trigger_price());
        if (const auto denial = check_size(spec_of(*instrument), limits, order, order.quantity(), order.quantity(), value_at)) {
            return denial;
        }
        if (const auto denial = check_pair(*instrument, order, order.quantity(), value_at)) {
            return denial;
        }
        if (const auto denial = check_band(order.instrument_id(), order.price(), order.trigger_price())) {
            return denial;
        }
        if (const auto denial = check_open_orders(order.instrument_id(), limits)) {
            return denial;
        }
        return check_rate(_config.submit_rate, _submits, RiskDenial::SubmitRate, reduces(order, order.quantity()));
    }

    RiskEngine::Denial RiskEngine::check_modify(const Order& order, const ModifyOrder& command) {
        if (_state == TradingState::Halted) {
            return RiskDenial::Halted;
        }
        const Instrument* instrument = _instruments.find(order.instrument_id());
        if (instrument == nullptr) {
            return RiskDenial::UnknownInstrument;
        }
        // What may still fill once modified, and what it is worth.
        Quantity leaves = order.leaves_quantity();
        const auto price = command.price ? command.price : order.price();
        const auto trigger = command.trigger_price ? command.trigger_price : order.trigger_price();
        const auto value_at = valuation(order.instrument_id(), price, trigger);
        if (command.quantity) {
            const InstrumentSpec& spec = spec_of(*instrument);
            const auto normalized = spec.make_quantity(*command.quantity);
            if (!normalized) {
                return RiskDenial::InvalidTerms;
            }
            const Quantity quantity = *normalized;
            // At or below what has filled, the venue refuses it, and nothing more may fill.
            leaves = checked_sub(quantity, order.filled_quantity()).value_or(Quantity(0, quantity.precision()));
            const bool grows = quantity > order.quantity();
            if (_state == TradingState::Reducing && grows && !reduces(order, leaves)) {
                return RiskDenial::NotReducing;
            }
            if (const auto denial = check_size(spec, limits_of(order.instrument_id()), order, quantity, leaves, value_at)) {
                return denial;
            }
        }
        if (command.quantity || command.price || command.trigger_price) {
            if (const auto denial = check_pair(*instrument, order, leaves, value_at)) {
                return denial;
            }
        }
        if (const auto denial = check_band(order.instrument_id(), command.price, command.trigger_price)) {
            return denial;
        }
        return check_rate(_config.modify_rate, _modifies, RiskDenial::ModifyRate);
    }

    RiskEngine::Denial RiskEngine::check_size(const InstrumentSpec& spec, const RiskLimits& limits, const Order& order, const Quantity quantity, const Quantity leaves,
                                              const std::optional<Price> value_at) const {
        if (spec.min_quantity() > quantity) {
            return RiskDenial::BelowMinQuantity;
        }
        if (spec.max_quantity() && quantity > *spec.max_quantity()) {
            return RiskDenial::AboveMaxQuantity;
        }
        // A stop-market order trades as a market one once triggered, when it is too late to say.
        const bool market = order.type() == OrderType::Market || order.type() == OrderType::StopMarket;
        if (market && spec.max_market_quantity() && quantity > *spec.max_market_quantity()) {
            return RiskDenial::AboveMaxMarketQuantity;
        }
        if (limits.max_order_quantity && quantity > *limits.max_order_quantity) {
            return RiskDenial::OrderQuantityLimit;
        }
        const auto value = value_at ? notional(*value_at, quantity) : std::nullopt;
        if (spec.min_notional() && value && *spec.min_notional() > *value) {
            return RiskDenial::BelowMinNotional;
        }
        if (limits.max_order_notional) {
            if (!value) {
                return value_at ? RiskDenial::OrderNotionalLimit : RiskDenial::NoReferencePrice; // or too large to hold
            }
            if (*value > *limits.max_order_notional) {
                return RiskDenial::OrderNotionalLimit;
            }
        }
        if (!limits.max_position_quantity && !limits.max_position_notional) {
            return std::nullopt;
        }
        const auto exposure = exposure_after(order, leaves);
        if (!exposure || (limits.max_position_quantity && *exposure > *limits.max_position_quantity)) {
            return RiskDenial::PositionLimit;
        }
        if (limits.max_position_notional) {
            if (!value_at) {
                return RiskDenial::NoReferencePrice;
            }
            const auto worth = notional(*value_at, *exposure);
            if (!worth || *worth > *limits.max_position_notional) {
                return RiskDenial::PositionLimit;
            }
        }
        return std::nullopt;
    }

    RiskEngine::Denial RiskEngine::check_pair(const Instrument& instrument, const Order& order, const Quantity leaves, const std::optional<Price> value_at) const {
        const auto* pair = std::get_if<CurrencyPair>(&instrument);
        if (pair == nullptr) {
            return std::nullopt;
        }
        if (order.side() == OrderSide::Sell) {
            const Position* position = _execution.position(order.instrument_id());
            const auto pending = pending_on_side(order, leaves);
            const bool held = position != nullptr && position->side() == PositionSide::Long && pending && *pending <= position->quantity();
            return held ? std::nullopt : Denial(RiskDenial::NotHeld);
        }

        const std::string_view venue = order.instrument_id().venue();
        const std::string_view quote = pair->quote_currency().symbol();
        const AccountBalance* balance = _execution.balance(venue, quote);
        const auto reported = _execution.balance_reported_at(venue, quote);
        if (balance == nullptr || !reported) {
            return std::nullopt; // the venue checks it
        }
        if (!value_at) {
            return RiskDenial::NoReferencePrice;
        }
        auto cost = notional(*value_at, leaves);
        for (const Order* open: _execution.open_orders()) {
            if (!cost) {
                break;
            }
            if (open->client_order_id() == order.client_order_id() || open->side() != OrderSide::Buy || open->ts_local() < *reported) {
                continue;
            }
            const Instrument* other = _instruments.find(open->instrument_id());
            const auto* other_pair = other != nullptr ? std::get_if<CurrencyPair>(other) : nullptr;
            if (other_pair == nullptr || open->instrument_id().venue() != venue || other_pair->quote_currency().symbol() != quote) {
                continue;
            }
            const auto at = valuation(open->instrument_id(), open->price(), open->trigger_price());
            const auto more = at ? notional(*at, open->leaves_quantity()) : std::nullopt;
            cost = more ? checked_add(*cost, *more) : std::nullopt;
        }
        const auto reserve = _execution.reserve(venue, quote);
        const auto available = reserve ? checked_sub(balance->free(), *reserve) : std::optional(balance->free());
        return cost && available && *cost <= *available ? std::nullopt : Denial(RiskDenial::NotAffordable);
    }

    RiskEngine::Denial RiskEngine::check_band(const InstrumentId& instrument, const std::optional<Price> price, const std::optional<Price> trigger_price) const {
        if (!_config.max_price_deviation_bps || (!price && !trigger_price)) {
            return std::nullopt;
        }
        const auto reference = reference_price(instrument);
        if (!reference) {
            return RiskDenial::NoReferencePrice;
        }
        for (const auto& given: {price, trigger_price}) {
            if (given && !within_bps(*given, *reference, *_config.max_price_deviation_bps)) {
                return RiskDenial::PriceBand;
            }
        }
        return std::nullopt;
    }

    RiskEngine::Denial RiskEngine::check_open_orders(const InstrumentId& instrument, const RiskLimits& limits) const {
        if (!limits.max_open_orders && !_config.max_open_orders) {
            return std::nullopt;
        }
        const auto open = _execution.open_orders();
        if (_config.max_open_orders && open.size() >= *_config.max_open_orders) {
            return RiskDenial::OpenOrdersLimit;
        }
        const auto of_instrument = std::ranges::count_if(open, [&](const Order* order) { return order->instrument_id() == instrument; });
        if (limits.max_open_orders && static_cast<std::size_t>(of_instrument) >= *limits.max_open_orders) {
            return RiskDenial::OpenOrdersLimit;
        }
        return std::nullopt;
    }

    RiskEngine::Denial RiskEngine::check_rate(const std::optional<RateLimit>& limit, RateWindow& window, const RiskDenial denial, const bool exempt) const {
        if (!limit) {
            return std::nullopt;
        }
        const auto now = _clock.now().since_epoch();
        if (window.full(*limit, now) && !exempt) {
            return denial;
        }
        window.add(now);
        return std::nullopt;
    }

    bool RiskEngine::verdict(const Order& order, const Denial denial) {
        ++_stats.checked;
        if (!denial) {
            return true;
        }
        ++_stats.denied;
        ++_stats.by_reason[static_cast<std::size_t>(*denial)];
        _last_denial = denial;
        if (_listener.on_denied) {
            const auto on_denied = _listener.on_denied;
            on_denied(order, *denial);
        }
        return false;
    }

    const RiskLimits& RiskEngine::limits_of(const InstrumentId& instrument) const {
        const auto it = _config.instrument_limits.find(instrument);
        return it == _config.instrument_limits.end() ? _config.limits : it->second;
    }

    std::optional<Price> RiskEngine::reference_price(const InstrumentId& instrument) const {
        return _prices ? _prices(instrument) : std::nullopt;
    }

    std::optional<Price> RiskEngine::valuation(const InstrumentId& instrument, const std::optional<Price> price, const std::optional<Price> trigger_price) const {
        if (price) {
            return price;
        }
        return trigger_price ? trigger_price : reference_price(instrument);
    }

    std::optional<Quantity> RiskEngine::pending_on_side(const Order& order, const Quantity leaves) const {
        Quantity pending = leaves;
        for (const Order* open: _execution.open_orders()) {
            if (open->instrument_id() == order.instrument_id() && open->side() == order.side() && open->client_order_id() != order.client_order_id()) {
                const auto sum = checked_add(pending, open->leaves_quantity());
                if (!sum) {
                    return std::nullopt;
                }
                pending = *sum;
            }
        }
        return pending;
    }

    bool RiskEngine::reduces(const Order& order, const Quantity leaves) const {
        const Position* position = _execution.position(order.instrument_id());
        if (position == nullptr || !position->reduced_by(order.side())) {
            return false;
        }
        const auto pending = pending_on_side(order, leaves);
        return pending && *pending <= position->quantity();
    }

    std::optional<Quantity> RiskEngine::exposure_after(const Order& order, const Quantity leaves) const {
        const Quantity zero(0, leaves.precision());
        Quantity same = zero;
        Quantity opposite = zero;
        if (const Position* position = _execution.position(order.instrument_id()); position != nullptr && position->is_open()) {
            (position->reduced_by(order.side()) ? opposite : same) = position->quantity();
        }
        const auto pending = pending_on_side(order, leaves);
        const auto total = pending ? checked_add(same, *pending) : std::nullopt;
        if (!total) {
            return std::nullopt;
        }
        return *total <= opposite ? zero : *total - opposite;
    }

    void RiskEngine::on_position(const Position& position) {
        const Instrument* instrument = _instruments.find(position.instrument_id());
        if (instrument == nullptr) {
            return;
        }
        const auto kept = _seen.find(position.instrument_id());
        // A position with fewer fills than seen is a new one: the venue's, after fills were missed.
        const bool fresh = kept == _seen.end() || position.fill_count() < kept->second.fills;
        const Money realized_before = fresh ? Money(0, position.realized_pnl().precision()) : kept->second.realized;

        add_pnl(quote_currency_of(*instrument).symbol(), position.realized_pnl(), -realized_before);
        for (const Commission& commission: position.commissions()) {
            Money before(0, commission.amount.precision());
            if (!fresh) {
                const auto& seen = kept->second.commissions;
                const auto it = std::ranges::find(seen, commission.currency.symbol(), [](const Commission& c) { return c.currency.symbol(); });
                if (it != seen.end()) {
                    before = it->amount;
                }
            }
            add_pnl(commission.currency.symbol(), -commission.amount, before);
        }

        Seen now{.realized = position.realized_pnl(),
                 .commissions = std::vector<Commission>(position.commissions().begin(), position.commissions().end()),
                 .fills = position.fill_count()};
        if (kept == _seen.end()) {
            _seen.emplace(position.instrument_id(), std::move(now));
        } else {
            kept->second = std::move(now);
        }
        check_loss();
    }

    void RiskEngine::add_pnl(const std::string_view currency, const Money gain, const Money adjustment) {
        const auto delta = checked_add(gain, adjustment);
        if (!delta || delta->raw() == 0) {
            return;
        }
        const auto it = _pnl.find(currency);
        if (it == _pnl.end()) {
            _pnl.emplace(std::string(currency), *delta);
        } else if (const auto sum = checked_add(it->second, *delta)) {
            it->second = *sum;
        }
    }

    void RiskEngine::check_loss() {
        for (const LossLimit& limit: _config.loss_limits) {
            const auto it = _pnl.find(limit.currency.symbol());
            if (it != _pnl.end() && -it->second > limit.max_loss) {
                if (_config.on_loss_limit > _state) {
                    ++_stats.loss_trips;
                    set_trading_state(_config.on_loss_limit);
                }
                return;
            }
        }
    }
}
