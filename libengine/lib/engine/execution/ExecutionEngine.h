#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "engine/data/ComponentState.h"
#include "engine/execution/ExecutionClient.h"
#include "engine/execution/ExecutionEngineError.h"
#include "engine/execution/ExecutionStats.h"
#include "engine/execution/OrderListener.h"
#include "engine/execution/PreTradeCheck.h"
#include "engine/execution/ReferencePrices.h"
#include "engine/time/Clock.h"
#include "model/account/AccountBalance.h"
#include "model/domain/Identifier.h"
#include "model/domain/InstrumentId.h"
#include "model/domain/Money.h"
#include "model/domain/Timestamp.h"
#include "model/funding/FundingPayment.h"
#include "model/instrument/InstrumentSpec.h"
#include "model/instrument/Instruments.h"
#include "model/order/ModifyOrder.h"
#include "model/order/Order.h"
#include "model/order/event/OrderEvent.h"
#include "model/position/Position.h"
#include "model/position/PositionSnapshot.h"
#include "tools/str/CString.h"
#include "tools/str/CStringMap.h"

namespace scoof {
    // Routes orders to execution clients, and keeps the orders, by client id, and the
    // positions, net per instrument, from what the clients report: the counterpart of the
    // DataEngine for trading.
    //
    // - Orders go to the client named, else to the one routed for their instrument's venue,
    //   else to the default one.
    // - An order is submitted when the engine hands it to its client: OrderSubmitted comes first,
    //   then what the client reports, perhaps from inside submit().
    // - Each order has an owner, the strategy that submitted it, told of its events and of the
    //   positions its fills moved; listeners of all orders are told of every event.
    // - Positions are the account's, net per instrument, as the venues keep them in one-way
    //   mode: moved by every fill, and checked against the venue's snapshots, or, of a pair,
    //   which no venue keeps a position of, against the balance of its base currency.
    // - A pre-trade check, if set, vets each submit and modify before anything else is done
    //   with it; one it denies is RiskDenied, and the order is not kept. Cancels always pass.
    //
    // Single-threaded, like the DataEngine. `instruments` and `clock` must outlive it.
    class ExecutionEngine final {
    public:
        // Keeps a listener for as long as it lives; must not outlive the engine. Move-only.
        class Listening final {
        public:
            Listening() noexcept = default;

            Listening(Listening&& other) noexcept:
                _engine(std::exchange(other._engine, nullptr)),
                _id(other._id) {}

            Listening& operator=(Listening&& other) noexcept {
                if (this != &other) {
                    end();
                    _engine = std::exchange(other._engine, nullptr);
                    _id = other._id;
                }
                return *this;
            }

            Listening(const Listening&) = delete;
            Listening& operator=(const Listening&) = delete;

            ~Listening() {
                end();
            }

            // Stops listening, from a listener too.
            void end() noexcept {
                if (_engine != nullptr) {
                    _engine->_listeners.erase(_id);
                    _engine = nullptr;
                }
            }

        private:
            friend class ExecutionEngine;

            Listening(ExecutionEngine* engine, const std::uint64_t id) noexcept:
                _engine(engine),
                _id(id) {}

            ExecutionEngine* _engine = nullptr;
            std::uint64_t _id = 0;
        };

        ExecutionEngine(const Instruments& instruments, Clock& clock) noexcept:
            _instruments(instruments),
            _clock(clock) {}

        ExecutionEngine(const ExecutionEngine&) = delete;
        ExecutionEngine& operator=(const ExecutionEngine&) = delete;

        // Detaches the clients before they are destroyed, so that what one reports as it goes
        // reaches no engine.
        ~ExecutionEngine();

        // ---- Lifecycle ----------------------------------------------------------------------

        [[nodiscard]]
        ComponentState state() const noexcept {
            return _state;
        }

        // Starts every client. Allowed from Ready and Stopped.
        [[nodiscard]]
        std::expected<void, ExecutionEngineError> start();

        // Stops every client. Allowed from Running.
        [[nodiscard]]
        std::expected<void, ExecutionEngineError> stop();

        // Forgets the orders, positions and counters, and resets every client; not while running.
        [[nodiscard]]
        std::expected<void, ExecutionEngineError> reset();

        // ---- Clients ------------------------------------------------------------------------

        // Takes `client`, routes its venue to it, and starts it if the engine runs.
        [[nodiscard]]
        std::expected<void, ExecutionEngineError> register_client(std::unique_ptr<ExecutionClient> client);

        // Routes the orders of `venue` to the client `client_id`; replaces any earlier route.
        [[nodiscard]]
        std::expected<void, ExecutionEngineError> register_venue_routing(std::string_view client_id, std::string_view venue);

        // Routes the orders no other route takes to `client_id`.
        [[nodiscard]]
        std::expected<void, ExecutionEngineError> set_default_client(std::string_view client_id);

        [[nodiscard]]
        ExecutionClient* client(std::string_view client_id) const;

        // ---- Pre-trade check ----------------------------------------------------------------

        // Has `check` vet the submits and modifies from now on, or none for null. It must
        // outlive the engine, or be unset first.
        void set_pre_trade_check(PreTradeCheck* check) noexcept {
            _check = check;
        }

        [[nodiscard]]
        PreTradeCheck* pre_trade_check() const noexcept {
            return _check;
        }

        // What a pair's position is seeded at when a balance is all that tells of it; see
        // process() of balances.
        void set_reference_prices(ReferencePrices prices) {
            _prices = std::move(prices);
        }

        // ---- Commands -----------------------------------------------------------------------

        // Submits `order`, made but not yet sent, for `owner`, to the client `client_id` if
        // named, else as routed. The order is known from now on, and submitted: OrderSubmitted
        // reaches the owner before the client has it.
        [[nodiscard]]
        std::expected<void, ExecutionEngineError> submit(Order order, std::string_view owner, std::optional<std::string_view> client_id = std::nullopt);

        // Asks the client that has the order for `command`'s terms.
        [[nodiscard]]
        std::expected<void, ExecutionEngineError> modify(const ModifyOrder& command);

        // Asks the client that has the order to cancel it.
        [[nodiscard]]
        std::expected<void, ExecutionEngineError> cancel(const ClientOrderId& id);

        // ---- What clients report ------------------------------------------------------------

        // Applies `event` to its order, and a fill to its position too, telling their listeners.
        // False if no order has its client id, or the order refused it.
        [[nodiscard]]
        bool process(const OrderEvent& event);

        // The venue's view of a position: seeds the engine's when it has none, and is checked
        // against it when it has. False for an instrument not loaded.
        [[nodiscard]]
        bool process(const PositionSnapshot& snapshot);

        // Funding the venue charged or paid the position of `payment`'s instrument, which keeps
        // it apart from its profit; every listener is told of the position, as it is no one
        // order's. False, counting it untracked, when no position of the instrument is held
        // here, as when the engine started after the venue's last snapshot of it.
        [[nodiscard]]
        bool process(const FundingPayment& payment);

        // The balances of the account on `venue`, as its client reports them, each taking the
        // place of the one kept of its currency. Venues keep no positions of pairs, only
        // balances, so the total of a pair's base currency, what is locked in its orders too,
        // less the reserve set for it, at the pair's size precision toward zero, is the venue's
        // view of the pair's position: it seeds the engine's when it has none, at the reference
        // price, and is checked against it when it has, but not while an order of the pair is
        // open, as the fill and the balance it moved come in either order. Only of a pair of
        // `venue` whose base currency no other pair of it has, as whose coins they are is not
        // known; of any venue's pairs if `venue` is empty. False, counting it untracked, if any
        // such balance tells nothing: of a currency two pairs have, below zero, which is
        // borrowed, or with no price to seed at.
        [[nodiscard]]
        bool process(std::string_view venue, std::span<const AccountBalance> balances);

        // Sets the engine's position to the venue's, as after fills were missed; false for one
        // that does not fit its instrument, or of one not loaded.
        [[nodiscard]]
        bool reset_position(const PositionSnapshot& snapshot);

        // ---- Orders and positions -----------------------------------------------------------

        [[nodiscard]]
        const Order* order(const ClientOrderId& id) const;

        // Who submitted the order; nothing for one not known.
        [[nodiscard]]
        std::optional<std::string_view> owner(const ClientOrderId& id) const;

        // The open orders, of `owner` if given, by client id.
        [[nodiscard]]
        std::vector<const Order*> open_orders(std::optional<std::string_view> owner = std::nullopt) const;

        [[nodiscard]]
        const Position* position(const InstrumentId& id) const;

        // The balance of `currency` the client of `venue` last reported; null if none was.
        [[nodiscard]]
        const AccountBalance* balance(std::string_view venue, std::string_view currency) const;

        // When the balance of `currency` on `venue` was last reported, by the engine's clock;
        // nothing if it never was. An order submitted since is not in what it has locked.
        [[nodiscard]]
        std::optional<LocalTime> balance_reported_at(std::string_view venue, std::string_view currency) const;

        // Keeps `amount` of `currency` on `venue` out of what the balances say the pairs hold:
        // coins of the account that are not the strategies', which would otherwise be taken
        // for a position of theirs, and closed with it. Replaces the reserve set before, and
        // outlasts reset(); for the balances reported from then on. False, setting nothing,
        // below zero.
        [[nodiscard]]
        bool set_reserve(std::string_view venue, std::string_view currency, Money amount);

        // The reserve set of `currency` on `venue`; nothing if none was.
        [[nodiscard]]
        std::optional<Money> reserve(std::string_view venue, std::string_view currency) const;

        // Forgets the closed orders; how many.
        std::size_t forget_closed();

        [[nodiscard]]
        const ExecutionStats& stats() const noexcept {
            return _stats;
        }

        // ---- Listeners ----------------------------------------------------------------------

        // Tells `listener` of the orders `owner` submits, and the positions their fills move.
        [[nodiscard("listening ends when the returned Listening is destroyed")]]
        Listening listen(const std::string_view owner, OrderListener listener) {
            return add_listener(std::string(owner), std::move(listener));
        }

        // Tells `listener` of every order's events, and every position.
        [[nodiscard("listening ends when the returned Listening is destroyed")]]
        Listening listen_all(OrderListener listener) {
            return add_listener(std::nullopt, std::move(listener));
        }

    private:
        friend class ExecutionClient;

        // Client ids and venues: inline up to 14 characters, and copied from one table to
        // another without allocating, as the DataEngine keeps them.
        using Name = CString<>;

        struct Entry final {
            Order order;
            std::string owner;
            Name client_id; // the client that has it
        };

        // A balance a venue's client reported, and when.
        struct Reported final {
            AccountBalance balance;
            LocalTime at{};
        };

        // The balances a venue's client reported, and the reserves set, by currency.
        struct Account final {
            CStringMap<Reported> balances;
            CStringMap<Money> reserves;
        };

        struct Listener final {
            std::optional<std::string> owner; // of every order, if none
            OrderListener listener;
        };

        [[nodiscard]]
        Listening add_listener(std::optional<std::string> owner, OrderListener listener);

        [[nodiscard]]
        ExecutionClient* route(std::optional<std::string_view> client_id, std::string_view venue) const;

        // Calls `ask` with the open order `id` and the client that has it, unless the engine
        // is not running or there is no such order or client. Defined in the source, as only
        // modify() and cancel() call it.
        template<typename Ask>
        [[nodiscard]]
        std::expected<void, ExecutionEngineError> with_open_order(const ClientOrderId& id, Ask&& ask);

        // Applies `event` to the order of `entry`, and a fill to its position. A fill the order
        // refuses still moved the venue's position, unless it is one the order had already.
        [[nodiscard]]
        bool apply(Entry& entry, const OrderEvent& event);

        void apply_fill(const std::string& owner, const OrderFilled& fill);

        // What is kept of the account on `venue`, made if new.
        [[nodiscard]]
        Account& account_of(std::string_view venue);

        // The one pair of `venue`, or of any if it is empty, loaded whose base currency is
        // `currency`; null if there is none, or `shared` is set, more than one.
        [[nodiscard]]
        const Instrument* pair_holding(std::string_view venue, std::string_view currency, bool& shared) const;

        // `balance` of the base currency of the pair of `spec`, less `reserve`, as a snapshot of
        // its position, with no entry price: flat if the reserve is all of it or more. Nothing
        // below zero, which is borrowed, or if it does not fit.
        [[nodiscard]]
        std::optional<PositionSnapshot> holding(const InstrumentSpec& spec, const AccountBalance& balance, std::optional<Money> reserve) const;

        // Seeds the position of `snapshot`, made of a balance, at the reference price if it
        // holds any; false, counting it untracked, if there is none.
        [[nodiscard]]
        bool seed(PositionSnapshot snapshot);

        [[nodiscard]]
        bool has_open_order(const InstrumentId& instrument) const;

        // Listener ids matching `owner`: those of every order, and `owner`'s.
        [[nodiscard]]
        std::vector<std::uint64_t> listeners_of(std::optional<std::string_view> owner) const;

        // Every listener's id, whoever it listens for.
        [[nodiscard]]
        std::vector<std::uint64_t> all_listeners() const;

        // Each listener is looked up as its turn comes, and called through a copy, so that one
        // may end itself or another, or submit, meanwhile.
        void notify_event(const Entry& entry, const OrderEvent& event);

        void notify_position(std::optional<std::string_view> owner, const Position& position);

        // Lifecycle hooks may register clients, so they run over a copy.
        [[nodiscard]]
        std::vector<ExecutionClient*> clients_snapshot() const;

        const Instruments& _instruments;
        Clock& _clock;
        ComponentState _state = ComponentState::Ready;
        PreTradeCheck* _check = nullptr;
        ReferencePrices _prices;

        CStringMap<std::unique_ptr<ExecutionClient>> _clients;
        CStringMap<Name> _venue_routing; // venue -> client id
        std::optional<Name> _default_client;

        std::unordered_map<ClientOrderId, Entry> _orders;
        std::unordered_map<InstrumentId, Position> _positions;
        std::map<std::string, Account, std::less<>> _accounts; // by venue
        ExecutionStats _stats;

        std::map<std::uint64_t, Listener> _listeners;
        std::uint64_t _next_listener = 0;
    };
}
