#pragma once

#include <chrono>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "engine/execution/ExecutionEngine.h"
#include "engine/execution/PreTradeCheck.h"
#include "engine/execution/ReferencePrices.h"
#include "engine/risk/RiskConfig.h"
#include "engine/risk/RiskDenial.h"
#include "engine/risk/RiskListener.h"
#include "engine/risk/RiskStats.h"
#include "engine/risk/TradingState.h"
#include "engine/time/Clock.h"
#include "model/domain/InstrumentId.h"
#include "model/domain/Money.h"
#include "model/domain/Price.h"
#include "model/domain/Quantity.h"
#include "model/instrument/InstrumentSpec.h"
#include "model/instrument/Instruments.h"
#include "model/order/ModifyOrder.h"
#include "model/order/Order.h"
#include "model/position/Commission.h"
#include "model/position/Position.h"

namespace scoof {
    // Vets each order command before the execution engine passes it on, as its PreTradeCheck,
    // and watches what the fills make of the positions.
    //
    // Before trade, in this order: the trading state; the instrument's own limits on quantity
    // and notional; the RiskLimits on the order and on the position it could make; of a pair,
    // what is held of its base currency and what its quote currency can pay for; the band
    // prices must stay in around the reference price; the open orders; the rate of submits and
    // modifies. A modify is checked for the terms it changes. Cancels are never checked. An
    // order that only shrinks the position is never held back by the rate of submits, which is
    // there against orders run away, not to keep a position open; it counts in it all the same,
    // so that it is the orders that open one that wait.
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
        RiskEngine(ExecutionEngine& execution, const Instruments& instruments, Clock& clock, RiskConfig config = {}, ReferencePrices prices = {});

        RiskEngine(const RiskEngine&) = delete;
        RiskEngine& operator=(const RiskEngine&) = delete;

        ~RiskEngine() override;

        // ---- Trading state ------------------------------------------------------------------

        [[nodiscard]]
        TradingState trading_state() const noexcept {
            return _state;
        }

        // Moves trading to `state`, telling the listener if that changed it: the kill switch.
        void set_trading_state(TradingState state);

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
        std::optional<Money> pnl(const std::string_view currency) const {
            const auto it = _pnl.find(currency);
            return it == _pnl.end() ? std::nullopt : std::optional(it->second);
        }

        // Counts profit and loss from zero again; leaves the trading state as it is.
        void reset_loss() {
            _pnl.clear();
        }

        // Forgets the profits, the positions seen, the rates and the counters, and makes trading
        // active again; for when the execution engine is reset.
        void reset();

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
        bool allow_submit(const Order& order, std::string_view owner) override;

        [[nodiscard]]
        bool allow_modify(const Order& order, const ModifyOrder& command) override;

    private:
        using Denial = std::optional<RiskDenial>;

        // The times of the commands within a rate limit's interval.
        class RateWindow final {
        public:
            // Whether one more command at `now` would be one too many.
            [[nodiscard]]
            bool full(const RateLimit& limit, std::chrono::milliseconds now);

            void add(const std::chrono::milliseconds now) {
                _times.push_back(now);
            }

        private:
            std::deque<std::chrono::milliseconds> _times;
        };

        // What a position held when last seen, to take what it made since from what it holds now.
        struct Seen final {
            Money realized;
            std::vector<Commission> commissions;
            std::uint64_t fills = 0;
        };

        [[nodiscard]]
        Denial check_submit(const Order& order);

        [[nodiscard]]
        Denial check_modify(const Order& order, const ModifyOrder& command);

        // The quantity of `order`, `leaves` of which may still fill, valued at `value_at`.
        [[nodiscard]]
        Denial check_size(const InstrumentSpec& spec, const RiskLimits& limits, const Order& order, Quantity quantity, Quantity leaves, std::optional<Price> value_at) const;

        // Of a pair, what a cash account can trade: `leaves` of `order`, valued at `value_at`,
        // with the other open orders on its side. A sell takes no more than the position holds
        // of the base currency. A buy, once the balance of the quote currency on the venue is
        // known, costs no more than its free part less the reserve: the open buys of the
        // venue's pairs in that currency submitted since it was reported are in the cost, as
        // what it has locked cannot count them yet. The venue would refuse what this denies;
        // denying it first keeps a strategy from sending it again and again.
        [[nodiscard]]
        Denial check_pair(const Instrument& instrument, const Order& order, Quantity leaves, std::optional<Price> value_at) const;

        // The prices given, against the reference price.
        [[nodiscard]]
        Denial check_band(const InstrumentId& instrument, std::optional<Price> price, std::optional<Price> trigger_price) const;

        // One more open order, of `instrument`.
        [[nodiscard]]
        Denial check_open_orders(const InstrumentId& instrument, const RiskLimits& limits) const;

        // The last check: a command it lets pass counts in the window.
        // One more command in `window`, unless that is one too many; `exempt`, it is counted
        // but never too many.
        [[nodiscard]]
        Denial check_rate(const std::optional<RateLimit>& limit, RateWindow& window, RiskDenial denial, bool exempt = false) const;

        // Counts the check of `order`, telling the listener of a denial; whether it passed.
        [[nodiscard]]
        bool verdict(const Order& order, Denial denial);

        [[nodiscard]]
        const RiskLimits& limits_of(const InstrumentId& instrument) const;

        [[nodiscard]]
        std::optional<Price> reference_price(const InstrumentId& instrument) const;

        [[nodiscard]]
        std::optional<Price> valuation(const InstrumentId& instrument, std::optional<Price> price, std::optional<Price> trigger_price) const;

        // What `leaves` of `order` and the other open orders of its instrument on its side could
        // fill; nothing if too much to hold.
        [[nodiscard]]
        std::optional<Quantity> pending_on_side(const Order& order, Quantity leaves) const;

        // Whether `leaves` of `order`, with the other open orders on its side, can only close the
        // position, never open one the other way.
        [[nodiscard]]
        bool reduces(const Order& order, Quantity leaves) const;

        // What the position could come to on the side of `order` if all on that side filled,
        // `leaves` of it among them; nothing if too much to hold.
        [[nodiscard]]
        std::optional<Quantity> exposure_after(const Order& order, Quantity leaves) const;

        // Adds what `position` made since it was last seen to the profits of its currencies.
        void on_position(const Position& position);

        // Adds `gain` and `adjustment` to the profit in `currency`; an amount too large to hold
        // leaves it as it was.
        void add_pnl(std::string_view currency, Money gain, Money adjustment);

        void check_loss();

        ExecutionEngine& _execution;
        const Instruments& _instruments;
        Clock& _clock;
        RiskConfig _config;
        ReferencePrices _prices;
        RiskListener _listener;
        TradingState _state = TradingState::Active;

        RateWindow _submits;
        RateWindow _modifies;

        std::map<std::string, Money, std::less<>> _pnl; // by currency
        std::unordered_map<InstrumentId, Seen> _seen;

        RiskStats _stats;
        std::optional<RiskDenial> _last_denial;
        ExecutionEngine::Listening _listening; // last: ends first
    };
}
