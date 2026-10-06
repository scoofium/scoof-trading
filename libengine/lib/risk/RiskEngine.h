#pragma once

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

#include "domain/Currency.h"
#include "domain/InstrumentId.h"
#include "domain/Money.h"
#include "domain/Price.h"
#include "domain/Quantity.h"
#include "execution/ExecutionEngine.h"
#include "execution/ModifyOrder.h"
#include "execution/PreTradeCheck.h"
#include "instrument/Instruments.h"
#include "instrument/InstrumentSpec.h"
#include "order/Order.h"
#include "order/OrderSide.h"
#include "position/Commission.h"
#include "position/Position.h"
#include "position/PositionSide.h"
#include "risk/RiskConfig.h"
#include "risk/RiskDenial.h"
#include "risk/TradingState.h"
#include "time/Clock.h"

namespace scoof {
    // What the risk engine has done, for monitoring.
    struct RiskStats final {
        std::uint64_t checked = 0;    // submits and modifies vetted
        std::uint64_t denied = 0;     // of those
        std::uint64_t loss_trips = 0; // times a loss limit made trading stricter
        std::array<std::uint64_t, RISK_DENIALS> by_reason{};

        [[nodiscard]]
        std::uint64_t denials(const RiskDenial reason) const noexcept {
            return by_reason[static_cast<std::size_t>(reason)];
        }
    };

    // What the risk engine tells: each command it denies, and each change of the trading state.
    struct RiskListener final {
        std::function<void(const Order& order, RiskDenial reason)> on_denied{};
        std::function<void(TradingState state)> on_state{};
    };

    // The price an instrument is taken to trade at, to value orders that have none and to bound
    // the prices of those that have: the last mid or trade, say. Nothing when none is known.
    using ReferencePrices = std::function<std::optional<Price<>>(const InstrumentId& instrument)>;

    // Vets each order command before the execution engine passes it on, as its PreTradeCheck,
    // and watches what the fills make of the positions.
    //
    // Before trade, in this order: the trading state; the instrument's own limits on quantity
    // and notional; the RiskLimits on the order and on the position it could make; the band
    // prices must stay in around the reference price; the open orders; the rate of submits and
    // modifies. A modify is checked for the terms it changes. Cancels are never checked.
    //
    // An order is valued at its price, else its trigger price, else the reference price. A limit
    // that needs a value and finds none denies the order, but the instrument's minimum notional,
    // which the venue checks anyway, then lets it pass.
    //
    // After trade: the realized profit less commissions, per currency, of every position, from
    // when the engine is made, reset() or reset_loss(). When it falls below a loss limit, trading
    // moves to config.on_loss_limit, and stays there until set_trading_state() moves it back:
    // call reset_loss() first, or the next fill trips it again.
    //
    // Registers itself with `execution` when made, and unregisters when destroyed; must not
    // outlive it. Reset it with the execution engine, which forgets its positions without a
    // word. Single-threaded, like it. `instruments` and `clock` must outlive it.
    class RiskEngine final: public PreTradeCheck {
    public:
        RiskEngine(ExecutionEngine& execution, const Instruments& instruments, Clock& clock, RiskConfig config = {}, ReferencePrices prices = {}):
            _execution(execution),
            _instruments(instruments),
            _clock(clock),
            _config(std::move(config)),
            _prices(std::move(prices)) {
            _execution.set_pre_trade_check(this);
            _listening = _execution.listen_all({.on_position = [this](const Position& position) { on_position(position); }});
        }

        RiskEngine(const RiskEngine&) = delete;
        RiskEngine& operator=(const RiskEngine&) = delete;

        ~RiskEngine() override {
            if (_execution.pre_trade_check() == this) {
                _execution.set_pre_trade_check(nullptr);
            }
        }

        // ---- Trading state ------------------------------------------------------------------

        [[nodiscard]]
        TradingState trading_state() const noexcept {
            return _state;
        }

        // Moves trading to `state`, telling the listener if that changed it: the kill switch.
        void set_trading_state(const TradingState state) {
            if (state == _state) {
                return;
            }
            _state = state;
            if (_listener.on_state) {
                const auto on_state = _listener.on_state;
                on_state(state);
            }
        }

        // ---- Configuration ------------------------------------------------------------------

        [[nodiscard]]
        const RiskConfig& config() const noexcept {
            return _config;
        }

        // Holds trading to `config` from the next command on.
        void set_config(RiskConfig config) {
            _config = std::move(config);
        }

        // Prices from `prices` from now on; none for empty.
        void set_reference_prices(ReferencePrices prices) {
            _prices = std::move(prices);
        }

        void set_listener(RiskListener listener) {
            _listener = std::move(listener);
        }

        // ---- Profit and loss ----------------------------------------------------------------

        // The realized profit less commissions in `currency` so far; nothing if none was made.
        [[nodiscard]]
        std::optional<Money<>> pnl(const std::string_view currency) const {
            const auto it = _pnl.find(currency);
            return it == _pnl.end() ? std::nullopt : std::optional(it->second);
        }

        // Counts profit and loss from zero again; leaves the trading state as it is.
        void reset_loss() {
            _pnl.clear();
        }

        // Forgets the profits, the positions seen, the rates and the counters, and makes trading
        // active again; for when the execution engine is reset.
        void reset() {
            _pnl.clear();
            _seen.clear();
            _submits = {};
            _modifies = {};
            _stats = {};
            _last_denial.reset();
            set_trading_state(TradingState::Active);
        }

        // ---- Monitoring ---------------------------------------------------------------------

        [[nodiscard]]
        const RiskStats& stats() const noexcept {
            return _stats;
        }

        [[nodiscard]]
        std::optional<RiskDenial> last_denial() const noexcept {
            return _last_denial;
        }

        // ---- PreTradeCheck ------------------------------------------------------------------

        [[nodiscard]]
        bool allow_submit(const Order& order, const std::string_view /*owner*/) override {
            return verdict(order, check_submit(order));
        }

        [[nodiscard]]
        bool allow_modify(const Order& order, const ModifyOrder& command) override {
            return verdict(order, check_modify(order, command));
        }

    private:
        using Denial = std::optional<RiskDenial>;

        // The times of the commands within a rate limit's interval.
        class RateWindow final {
        public:
            // Whether one more command at `now` would be one too many.
            [[nodiscard]]
            bool full(const RateLimit& limit, const std::chrono::milliseconds now) {
                while (!_times.empty() && _times.front() <= now - limit.interval) {
                    _times.pop_front();
                }
                return _times.size() >= limit.count;
            }

            void add(const std::chrono::milliseconds now) {
                _times.push_back(now);
            }

        private:
            std::deque<std::chrono::milliseconds> _times;
        };

        // What a position held when last seen, to take what it made since from what it holds now.
        struct Seen final {
            Money<> realized;
            std::vector<Commission> commissions;
            std::uint64_t fills = 0;
        };

        Denial check_submit(const Order& order) {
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
            if (const auto denial = check_band(order.instrument_id(), order.price(), order.trigger_price())) {
                return denial;
            }
            if (const auto denial = check_open_orders(order.instrument_id(), limits)) {
                return denial;
            }
            return check_rate(_config.submit_rate, _submits, RiskDenial::SubmitRate);
        }

        Denial check_modify(const Order& order, const ModifyOrder& command) {
            if (_state == TradingState::Halted) {
                return RiskDenial::Halted;
            }
            const Instrument* instrument = _instruments.find(order.instrument_id());
            if (instrument == nullptr) {
                return RiskDenial::UnknownInstrument;
            }
            if (command.quantity) {
                const InstrumentSpec& spec = spec_of(*instrument);
                const auto normalized = spec.make_quantity(*command.quantity);
                if (!normalized) {
                    return RiskDenial::InvalidTerms;
                }
                const Quantity<> quantity = *normalized;
                // At or below what has filled, the venue refuses it, and nothing more may fill.
                const Quantity<> leaves = checked_sub(quantity, order.filled_quantity()).value_or(Quantity<>(0, quantity.precision()));
                const bool grows = !details::at_most(quantity, order.quantity());
                if (_state == TradingState::Reducing && grows && !reduces(order, leaves)) {
                    return RiskDenial::NotReducing;
                }
                const auto price = command.price ? command.price : order.price();
                const auto trigger = command.trigger_price ? command.trigger_price : order.trigger_price();
                const auto value_at = valuation(order.instrument_id(), price, trigger);
                if (const auto denial = check_size(spec, limits_of(order.instrument_id()), order, quantity, leaves, value_at)) {
                    return denial;
                }
            }
            if (const auto denial = check_band(order.instrument_id(), command.price, command.trigger_price)) {
                return denial;
            }
            return check_rate(_config.modify_rate, _modifies, RiskDenial::ModifyRate);
        }

        // The quantity of `order`, `leaves` of which may still fill, valued at `value_at`.
        Denial check_size(const InstrumentSpec& spec, const RiskLimits& limits, const Order& order, const Quantity<> quantity, const Quantity<> leaves,
                          const std::optional<Price<>> value_at) const {
            if (!details::at_most(spec.min_quantity(), quantity)) {
                return RiskDenial::BelowMinQuantity;
            }
            if (spec.max_quantity() && !details::at_most(quantity, *spec.max_quantity())) {
                return RiskDenial::AboveMaxQuantity;
            }
            if (limits.max_order_quantity && !details::at_most(quantity, *limits.max_order_quantity)) {
                return RiskDenial::OrderQuantityLimit;
            }
            const auto value = value_at ? notional(*value_at, quantity) : std::nullopt;
            if (spec.min_notional() && value && !details::at_most(*spec.min_notional(), *value)) {
                return RiskDenial::BelowMinNotional;
            }
            if (limits.max_order_notional) {
                if (!value) {
                    return value_at ? RiskDenial::OrderNotionalLimit : RiskDenial::NoReferencePrice; // or too large to hold
                }
                if (!details::at_most(*value, *limits.max_order_notional)) {
                    return RiskDenial::OrderNotionalLimit;
                }
            }
            if (!limits.max_position_quantity && !limits.max_position_notional) {
                return std::nullopt;
            }
            const auto exposure = exposure_after(order, leaves);
            if (!exposure || (limits.max_position_quantity && !details::at_most(*exposure, *limits.max_position_quantity))) {
                return RiskDenial::PositionLimit;
            }
            if (limits.max_position_notional) {
                if (!value_at) {
                    return RiskDenial::NoReferencePrice;
                }
                const auto worth = notional(*value_at, *exposure);
                if (!worth || !details::at_most(*worth, *limits.max_position_notional)) {
                    return RiskDenial::PositionLimit;
                }
            }
            return std::nullopt;
        }

        // The prices given, against the reference price.
        Denial check_band(const InstrumentId& instrument, const std::optional<Price<>> price, const std::optional<Price<>> trigger_price) const {
            if (!_config.max_price_deviation_bps || (!price && !trigger_price)) {
                return std::nullopt;
            }
            const auto reference = reference_price(instrument);
            if (!reference) {
                return RiskDenial::NoReferencePrice;
            }
            for (const auto& given: {price, trigger_price}) {
                if (given && !within_band(*given, *reference, *_config.max_price_deviation_bps)) {
                    return RiskDenial::PriceBand;
                }
            }
            return std::nullopt;
        }

        // One more open order, of `instrument`.
        Denial check_open_orders(const InstrumentId& instrument, const RiskLimits& limits) const {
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

        // The last check: a command it lets pass counts in the window.
        Denial check_rate(const std::optional<RateLimit>& limit, RateWindow& window, const RiskDenial denial) const {
            if (!limit) {
                return std::nullopt;
            }
            const auto now = _clock.now();
            if (window.full(*limit, now)) {
                return denial;
            }
            window.add(now);
            return std::nullopt;
        }

        bool verdict(const Order& order, const Denial denial) {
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

        [[nodiscard]]
        const RiskLimits& limits_of(const InstrumentId& instrument) const {
            const auto it = _config.instrument_limits.find(instrument);
            return it == _config.instrument_limits.end() ? _config.limits : it->second;
        }

        [[nodiscard]]
        std::optional<Price<>> reference_price(const InstrumentId& instrument) const {
            return _prices ? _prices(instrument) : std::nullopt;
        }

        [[nodiscard]]
        std::optional<Price<>> valuation(const InstrumentId& instrument, const std::optional<Price<>> price, const std::optional<Price<>> trigger_price) const {
            if (price) {
                return price;
            }
            return trigger_price ? trigger_price : reference_price(instrument);
        }

        // What `leaves` of `order` and the other open orders of its instrument on its side could
        // fill; nothing if too much to hold.
        [[nodiscard]]
        std::optional<Quantity<>> pending_on_side(const Order& order, const Quantity<> leaves) const {
            Quantity<> pending = leaves;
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

        // Whether `leaves` of `order`, with the other open orders on its side, can only close the
        // position, never open one the other way.
        [[nodiscard]]
        bool reduces(const Order& order, const Quantity<> leaves) const {
            const Position* position = _execution.position(order.instrument_id());
            if (position == nullptr || !position->is_open() || (position->side() == PositionSide::Long) == (order.side() == OrderSide::Buy)) {
                return false;
            }
            const auto pending = pending_on_side(order, leaves);
            return pending && details::at_most(*pending, position->quantity());
        }

        // What the position could come to on the side of `order` if all on that side filled,
        // `leaves` of it among them; nothing if too much to hold.
        [[nodiscard]]
        std::optional<Quantity<>> exposure_after(const Order& order, const Quantity<> leaves) const {
            const Quantity<> zero(0, leaves.precision());
            Quantity<> same = zero;
            Quantity<> opposite = zero;
            if (const Position* position = _execution.position(order.instrument_id()); position != nullptr && position->is_open()) {
                const bool along = (position->side() == PositionSide::Long) == (order.side() == OrderSide::Buy);
                (along ? same : opposite) = position->quantity();
            }
            const auto pending = pending_on_side(order, leaves);
            const auto total = pending ? checked_add(same, *pending) : std::nullopt;
            if (!total) {
                return std::nullopt;
            }
            return details::at_most(*total, opposite) ? zero : *total - opposite;
        }

        // What `quantity` is worth at `price`, whichever its sign; nothing if too much to hold.
        [[nodiscard]]
        static std::optional<Money<>> notional(const Price<> price, const Quantity<> quantity) noexcept {
            const auto value = checked_mul(price, quantity);
            if (!value) {
                return std::nullopt;
            }
            return value->raw() < 0 ? -*value : *value;
        }

        // Whether |price - reference| <= |reference| * bps / 10000, exactly.
        [[nodiscard]]
        static bool within_band(const Price<> price, const Price<> reference, const std::uint32_t bps) noexcept {
            const FixedPrecision precision = std::max(price.precision(), reference.precision());
            const auto at = rescale(price, precision);
            const auto from = rescale(reference, precision);
            const auto difference = at && from ? checked_sub(*at, *from) : std::nullopt;
            if (!difference) {
                return false;
            }
            const auto deviation = checked_mul(magnitude(*difference), 10'000);
            const auto allowed = checked_mul(magnitude(*from), bps);
            return deviation && allowed && *deviation <= *allowed;
        }

        [[nodiscard]]
        static Price<> magnitude(const Price<> price) noexcept {
            return price.raw() < 0 ? -price : price;
        }

        // a + b at the finer of their precisions; nothing if out of range.
        [[nodiscard]]
        static std::optional<Money<>> add(const Money<> a, const Money<> b) noexcept {
            const FixedPrecision precision = std::max(a.precision(), b.precision());
            const auto finer_a = rescale(a, precision);
            const auto finer_b = rescale(b, precision);
            return finer_a && finer_b ? checked_add(*finer_a, *finer_b) : std::nullopt;
        }

        // Adds what `position` made since it was last seen to the profits of its currencies.
        void on_position(const Position& position) {
            const Instrument* instrument = _instruments.find(position.instrument_id());
            if (instrument == nullptr) {
                return;
            }
            const auto kept = _seen.find(position.instrument_id());
            // A position with fewer fills than seen is a new one: the venue's, after fills were missed.
            const bool fresh = kept == _seen.end() || position.fill_count() < kept->second.fills;
            const Money<> realized_before = fresh ? Money<>(0, position.realized_pnl().precision()) : kept->second.realized;

            const Currency& quote = std::visit([](const auto& kind) -> const Currency& { return kind.quote_currency(); }, *instrument);
            add_pnl(quote.symbol(), position.realized_pnl(), -realized_before);
            for (const Commission& commission: position.commissions()) {
                Money<> before(0, commission.amount.precision());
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

        // Adds `gain` and `adjustment` to the profit in `currency`; an amount too large to hold
        // leaves it as it was.
        void add_pnl(const std::string_view currency, const Money<> gain, const Money<> adjustment) {
            const auto delta = add(gain, adjustment);
            if (!delta || delta->raw() == 0) {
                return;
            }
            const auto it = _pnl.find(currency);
            if (it == _pnl.end()) {
                _pnl.emplace(std::string(currency), *delta);
            } else if (const auto sum = add(it->second, *delta)) {
                it->second = *sum;
            }
        }

        void check_loss() {
            for (const LossLimit& limit: _config.loss_limits) {
                const auto it = _pnl.find(limit.currency.symbol());
                if (it != _pnl.end() && !details::at_most(-it->second, limit.max_loss)) {
                    if (_config.on_loss_limit > _state) {
                        ++_stats.loss_trips;
                        set_trading_state(_config.on_loss_limit);
                    }
                    return;
                }
            }
        }

        ExecutionEngine& _execution;
        const Instruments& _instruments;
        Clock& _clock;
        RiskConfig _config;
        ReferencePrices _prices;
        RiskListener _listener;
        TradingState _state = TradingState::Active;

        RateWindow _submits;
        RateWindow _modifies;

        std::map<std::string, Money<>, std::less<>> _pnl; // by currency
        std::unordered_map<InstrumentId, Seen> _seen;

        RiskStats _stats;
        std::optional<RiskDenial> _last_denial;
        ExecutionEngine::Listening _listening; // last: ends first
    };
}
