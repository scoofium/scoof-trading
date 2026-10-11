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
#include <vector>

#include "QuoteTick.h"
#include "TradeTick.h"
#include "domain/Currency.h"
#include "domain/Identifier.h"
#include "domain/InstrumentId.h"
#include "domain/Money.h"
#include "domain/Quantity.h"
#include "execution/ExecutionEngine.h"
#include "instrument/Instruments.h"
#include "order/ModifyOrder.h"
#include "order/Order.h"
#include "order/OrderEvent.h"
#include "order/OrderSide.h"
#include "sim/OrderMatcher.h"
#include "sim/SimAccount.h"
#include "time/Clock.h"

namespace scoof::sim {
    // The currency a fill on `instrument` settles in, and so what an account trading it holds:
    // a derivative's settlement currency, a pair's quote currency.
    [[nodiscard]]
    const Currency& settlement_of(const Instrument& instrument);

    // What a venue charges, in millionths of a fill's notional: 550 is 0.055%. Below zero is a
    // rebate.
    struct Fees final {
        std::int64_t maker_ppm = 0;
        std::int64_t taker_ppm = 0;
    };

    // What an account starts with.
    struct Deposit final {
        Currency currency;
        Money<> amount;
    };

    struct SimulatedExchangeConfig final {
        // From when a command is sent to when the venue acts on it; the venue answers at once.
        std::chrono::milliseconds latency{0};
        MatchingOptions matching{};
        Fees fees{};                                       // of each instrument not in instrument_fees
        std::unordered_map<InstrumentId, Fees> instrument_fees{}; // in place of `fees`
        std::vector<Deposit> deposits{};
    };

    // What a simulated venue has done, for monitoring.
    struct SimulatedExchangeStats final {
        std::uint64_t orders = 0;            // submits it acted on
        std::uint64_t rejected = 0;          // of those
        std::uint64_t fills = 0;
        std::uint64_t modifies_refused = 0;  // modifies it kept the order's terms through
        std::uint64_t cancels_too_late = 0;  // of orders no longer working
    };

    // A venue in a backtest: the ExecutionClient of its venue's instruments, which works their
    // orders in OrderMatchers against the market data process() is given, and reports what
    // becomes of them to the execution engine, as the venue would.
    //
    // A command reaches the venue `latency` after it is sent, on the clock's timers; at once,
    // from inside the call, if there is none. Fills are charged their Fees, in the currency the
    // instrument settles in, and go to the account. A reduce-only order is refused unless it
    // reduces the account's position, whatever other orders would do.
    //
    // Reports go out in the order the venue makes them, after it has done what made them: a
    // listener that sends a command from inside one, with no latency, finds the venue as it was
    // left, and its own reports come after those before them.
    //
    // Single-threaded. `instruments` and `clock` must outlive it, and its timers too.
    class SimulatedExchange final: public ExecutionClient {
    public:
        SimulatedExchange(std::string_view venue, const Instruments& instruments, Clock& clock, SimulatedExchangeConfig config = {});

        void start() override {}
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
            Quantity<> quantity;
            Quantity<> filled;
        };

        struct SubmitCommand final {
            WorkingOrder order;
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
        bool reduces(const InstrumentId& instrument, OrderSide side, Quantity<> quantity) const;

        [[nodiscard]]
        const Fees& fees_of(const InstrumentId& instrument) const;

        // Does what the matcher did to the orders and the account, and queues its reports.
        void record(const std::vector<MatchEvent>& events);
        void record_fill(const MatchFill& fill);

        // Sends the reports queued, in order, unless that is under way further up the stack: a
        // listener may send a command from inside one.
        void flush();

        std::string _venue;
        const Instruments& _instruments;
        Clock& _clock;
        SimulatedExchangeConfig _config;

        std::unordered_map<InstrumentId, OrderMatcher> _matchers;
        std::unordered_map<ClientOrderId, Placed> _placed;
        SimAccount _account;
        SimulatedExchangeStats _stats;
        std::uint64_t _next_venue_id = 0;
        std::uint64_t _next_trade_id = 0;

        std::deque<OrderEvent> _outbox;
        bool _flushing = false;

        std::map<std::uint64_t, ClockTimer> _in_flight;
        std::uint64_t _next_command = 0;
    };
}
