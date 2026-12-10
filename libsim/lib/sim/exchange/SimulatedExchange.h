#pragma once

#include <chrono>
#include <cstdint>
#include <deque>
#include <expected>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "engine/execution/ExecutionEngine.h"
#include "engine/time/Clock.h"
#include "model/book/OrderBookDeltas.h"
#include "model/domain/Currency.h"
#include "model/domain/Identifier.h"
#include "model/domain/InstrumentId.h"
#include "model/domain/Money.h"
#include "model/domain/Price.h"
#include "model/domain/Quantity.h"
#include "model/domain/Timestamp.h"
#include "model/funding/FundingRate.h"
#include "model/instrument/CurrencyPair.h"
#include "model/instrument/Instruments.h"
#include "model/order/ModifyOrder.h"
#include "model/order/Order.h"
#include "model/order/OrderSide.h"
#include "model/order/event/OrderEvent.h"
#include "model/position/Position.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"
#include "sim/account/SimAccount.h"
#include "sim/exchange/Fees.h"
#include "sim/exchange/Settlement.h"
#include "sim/exchange/SimulatedExchangeConfig.h"
#include "sim/exchange/SimulatedExchangeStats.h"
#include "sim/matching/MatchRefusal.h"
#include "sim/matching/OrderMatcher.h"
#include "sim/matching/WorkingOrder.h"

namespace scoof::sim {
    // A venue in a backtest: the ExecutionClient of its venue's instruments, which works their
    // orders in OrderMatchers against the market data process() is given, and reports what
    // becomes of them to the execution engine, as the venue would.
    //
    // A command reaches the venue `latency` after it is sent, on the clock's timers; at once,
    // from inside the call, if there is none. Fills are charged their Fees, in the currency the
    // instrument settles in, and go to the account; one the account cannot hold, as out of
    // range, is no fill, and cancels its order; a deposit it cannot hold is left out, and
    // counted. A reduce-only order is refused unless it reduces the account's position,
    // whatever other orders would do.
    //
    // A pair trades as on a spot account, as Bybit's and OKX's do: its fills are cash, a buy's
    // fee is charged in the base currency it receives and a sell's in the quote currency, and
    // an order is refused that the balance it spends cannot pay for, less what the open orders
    // have locked of it: a buy valued at its price, else its trigger price, else the ask, else
    // the last trade. New terms for one are refused likewise, its own lock given back. A venue that trades pairs reports its balances to the engine as a real
    // one does: when the engine starts it, and as fills and orders move them.
    //
    // Funding is charged to the open positions at each funding time, at the last rate given for
    // it: a forecast at the time it falls due, on the clock's timers, and a settled rate as it
    // comes, unless that time was charged already. A position pays, or is paid, its quantity
    // times the mark price times the rate, in the currency it settles in, rounded half away from
    // zero: the rate's mark price, or else the middle of the last quote, or else the last trade.
    // That is what linear contracts pay, the only kind the model has.
    //
    // Reports go out in the order the venue makes them, after it has done what made them: a
    // listener that sends a command from inside one, with no latency, finds the venue as it was
    // left, and its own reports come after those before them.
    //
    // Of one thread, the backtest's, which its clock's timers fire on too. `instruments` and
    // `clock` must outlive it, and its timers too.
    class SimulatedExchange final: public ExecutionClient {
    public:
        SimulatedExchange(std::string_view venue, const Instruments& instruments, Clock& clock, SimulatedExchangeConfig config = {});

        // Reports the balances of a venue that trades pairs.
        void start() override;
        void stop() override {}

        // Forgets the orders, the market, the account (back to its deposits), the commands in
        // flight, and the counters.
        void reset() override;

        void submit(const Order& order) override;
        void modify(const Order& order, const ModifyOrder& command) override;
        void cancel(const Order& order) override;

        // The market data of its venue's instruments, which the orders work against; that of
        // others is let pass.
        void process(const QuoteTick& quote);
        void process(const TradeTick& trade);
        // The order book's updates, which tell the matcher what each price shows, for its
        // queues; nothing fills on them.
        void process(const OrderBookDeltas& deltas);
        // A funding rate, charged as above.
        void process(const FundingRate& funding);

        [[nodiscard]]
        std::string_view venue_name() const noexcept {
            return _venue;
        }

        [[nodiscard]]
        const SimAccount& account() const noexcept {
            return _account;
        }

        [[nodiscard]]
        const SimulatedExchangeStats& stats() const noexcept {
            return _stats;
        }

        // The price `position` would close at now: the bid for a long, the ask for a short, as
        // a market order would get; the last trade's where there is no quote. Nothing for an
        // instrument it has had no market data of.
        [[nodiscard]]
        std::optional<Price> mark(const Position& position) const;

        // When funding was last charged or paid, its funding time; nothing before any was.
        [[nodiscard]]
        std::optional<std::chrono::milliseconds> last_funding() const noexcept {
            return _last_funding;
        }

        // What the account is worth in `currency`, its open positions closed at mark(): see
        // SimAccount::equity().
        [[nodiscard]]
        std::optional<Money> equity(std::string_view currency) const;

        // Null for an instrument it has had nothing of.
        [[nodiscard]]
        const OrderMatcher* matcher(const InstrumentId& instrument) const;

        // Commands sent, not yet reached the venue.
        [[nodiscard]]
        std::size_t in_flight() const noexcept {
            return _in_flight.size();
        }

    private:
        // An order the venue has, and what of it filled.
        struct Placed final {
            InstrumentId instrument;
            VenueOrderId venue_order_id;
            OrderSide side = OrderSide::Buy;
            Quantity quantity;
            Quantity filled;
            std::optional<Price> price{}; // what it is worth at, to lock: its price, or trigger price
        };

        // The last rate given for a funding time not charged yet, and the timer that charges it.
        struct PendingFunding final {
            FundingRate rate;
            ClockTimer timer;
        };

        struct SubmitCommand final {
            ClientOrderId client_order_id;
            // Refused only by prices that do not fit its type, which an Order never has.
            std::expected<WorkingOrder, MatchRefusal> order;
            InstrumentId instrument;
            bool reduce_only = false;
        };

        // Runs `act` once the latency has passed.
        void send(std::move_only_function<void()> act);

        // What the venue does with each command when it reaches it.
        void act_submit(SubmitCommand command);
        void act_modify(const InstrumentId& instrument, const ModifyOrder& command);
        void act_cancel(const InstrumentId& instrument, const ClientOrderId& id);

        // The matcher of `instrument`, made the first time; null for one not loaded.
        OrderMatcher* matcher_for(const InstrumentId& instrument);

        // Whether a reduce-only order on `side` of `quantity` reduces the account's position.
        [[nodiscard]]
        bool reduces(const InstrumentId& instrument, OrderSide side, Quantity quantity) const;

        // Of a pair, whether the balance an order spends pays for `order`, of `instrument`: see
        // above; with the lock of the order it would replace, `replaced`, given back.
        [[nodiscard]]
        bool covered(const CurrencyPair& pair, const InstrumentId& instrument, const WorkingOrder& order,
                     const std::optional<ClientOrderId>& replaced = std::nullopt) const;

        // What the open orders of pairs have locked of `currency`, at its precision: the base
        // currency of sells, the quote currency of buys at their prices; but for `except`.
        [[nodiscard]]
        Money locked(const Currency& currency, const std::optional<ClientOrderId>& except = std::nullopt) const;

        // Puts the config's deposits in the account, counting those it cannot hold.
        void deposit_all();

        // The account's balances, with what is locked of each, to the engine.
        void report_balances();

        [[nodiscard]]
        const Fees& fees_of(const InstrumentId& instrument) const;

        // Does what the matcher did to the orders and the account, and queues its reports.
        void record(const std::vector<MatchEvent>& events);
        void record_fill(const MatchFill& fill);

        // Charges the open position of the rate's instrument, if there is one, and remembers
        // its funding time as charged.
        void charge(const FundingRate& funding);

        // Sends the reports queued, in order, unless that is under way further up the stack: a
        // listener may send a command from inside one.
        void flush();

        std::string _venue;
        const Instruments& _instruments;
        Clock& _clock;
        SimulatedExchangeConfig _config;

        std::unordered_map<InstrumentId, OrderMatcher> _matchers;
        std::unordered_map<ClientOrderId, Placed> _placed;
        std::unordered_map<InstrumentId, PendingFunding> _funding;
        std::unordered_map<InstrumentId, VenueTime> _funded_until; // the last funding time charged
        std::optional<std::chrono::milliseconds> _last_funding;
        SimAccount _account;
        SimulatedExchangeStats _stats;
        std::uint64_t _next_venue_id = 0;
        std::uint64_t _next_trade_id = 0;

        std::deque<OrderEvent> _outbox;
        bool _flushing = false;
        bool _trades_pairs = false;      // of its venue's instruments, some are pairs
        bool _balances_changed = false;  // since they were last reported

        std::map<std::uint64_t, ClockTimer> _in_flight;
        std::uint64_t _next_command = 0;
    };
}
