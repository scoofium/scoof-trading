#pragma once

#include <algorithm>
#include <chrono>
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
#include <variant>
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
#include "model/funding/FundingPayment.h"
#include "model/instrument/Instruments.h"
#include "model/order/ModifyOrder.h"
#include "model/order/Order.h"
#include "model/order/event/OrderEvent.h"
#include "model/position/Position.h"
#include "model/position/PositionSnapshot.h"
#include "tools/decimal/details/MathUtils.h"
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

        ~ExecutionEngine() {
            for (auto& [id, client]: _clients) {
                client->_engine = nullptr;
            }
        }

        // ---- Lifecycle ----------------------------------------------------------------------

        [[nodiscard]]
        ComponentState state() const noexcept {
            return _state;
        }

        // Starts every client. Allowed from Ready and Stopped.
        [[nodiscard]]
        std::expected<void, ExecutionEngineError> start() {
            if (_state == ComponentState::Running) {
                return std::unexpected(ExecutionEngineError::InvalidState);
            }
            _state = ComponentState::Running;
            for (auto* client: clients_snapshot()) {
                client->start();
            }
            return {};
        }

        // Stops every client. Allowed from Running.
        [[nodiscard]]
        std::expected<void, ExecutionEngineError> stop() {
            if (_state != ComponentState::Running) {
                return std::unexpected(ExecutionEngineError::InvalidState);
            }
            _state = ComponentState::Stopped;
            for (auto* client: clients_snapshot()) {
                client->stop();
            }
            return {};
        }

        // Forgets the orders, positions and counters, and resets every client; not while running.
        [[nodiscard]]
        std::expected<void, ExecutionEngineError> reset() {
            if (_state == ComponentState::Running) {
                return std::unexpected(ExecutionEngineError::InvalidState);
            }
            _orders.clear();
            _positions.clear();
            for (auto& [venue, account]: _accounts) {
                account.balances.clear(); // the reserves are the account's, not of the run
            }
            _stats = {};
            _state = ComponentState::Ready;
            for (auto* client: clients_snapshot()) {
                client->reset();
            }
            return {};
        }

        // ---- Clients ------------------------------------------------------------------------

        // Takes `client`, routes its venue to it, and starts it if the engine runs.
        [[nodiscard]]
        std::expected<void, ExecutionEngineError> register_client(std::unique_ptr<ExecutionClient> client) {
            if (!client) {
                return std::unexpected(ExecutionEngineError::NoClient);
            }
            if (_clients.contains(client->id())) {
                return std::unexpected(ExecutionEngineError::DuplicateClient);
            }
            ExecutionClient& registered = *client;
            registered._engine = this;
            if (registered._venue) {
                _venue_routing.insert_or_assign(*registered._venue, registered._id);
            }
            _clients.emplace(registered._id, std::move(client));
            if (_state == ComponentState::Running) {
                registered.start();
            }
            return {};
        }

        // Routes the orders of `venue` to the client `client_id`; replaces any earlier route.
        [[nodiscard]]
        std::expected<void, ExecutionEngineError> register_venue_routing(const std::string_view client_id, const std::string_view venue) {
            const auto it = _clients.find(client_id);
            if (it == _clients.end()) {
                return std::unexpected(ExecutionEngineError::NoClient);
            }
            _venue_routing.insert_or_assign(Name(venue), it->first);
            return {};
        }

        // Routes the orders no other route takes to `client_id`.
        [[nodiscard]]
        std::expected<void, ExecutionEngineError> set_default_client(const std::string_view client_id) {
            const auto it = _clients.find(client_id);
            if (it == _clients.end()) {
                return std::unexpected(ExecutionEngineError::NoClient);
            }
            _default_client = it->first;
            return {};
        }

        [[nodiscard]]
        ExecutionClient* client(const std::string_view client_id) const {
            const auto it = _clients.find(client_id);
            return it == _clients.end() ? nullptr : it->second.get();
        }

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
        std::expected<void, ExecutionEngineError> submit(Order order, const std::string_view owner, const std::optional<std::string_view> client_id = std::nullopt) {
            if (_state != ComponentState::Running) {
                return std::unexpected(ExecutionEngineError::InvalidState);
            }
            const ClientOrderId id = order.client_order_id();
            if (_orders.contains(id)) {
                return std::unexpected(ExecutionEngineError::DuplicateOrder);
            }
            ExecutionClient* client = route(client_id, order.instrument_id().venue());
            if (client == nullptr) {
                return std::unexpected(ExecutionEngineError::NoClient);
            }
            if (_check != nullptr && !_check->allow_submit(order, owner)) {
                return std::unexpected(ExecutionEngineError::RiskDenied);
            }
            Entry& entry = _orders.emplace(id, Entry{.order = std::move(order), .owner = std::string(owner), .client_id = client->_id}).first->second;
            ++_stats.orders;
            const auto now = _clock.now();
            apply(entry, OrderSubmitted{.client_order_id = id, .ts_venue = now, .ts_local = now});
            client->submit(entry.order); // may answer before returning
            return {};
        }

        // Asks the client that has the order for `command`'s terms.
        [[nodiscard]]
        std::expected<void, ExecutionEngineError> modify(const ModifyOrder& command) {
            if (!command.quantity && !command.price && !command.trigger_price) {
                return std::unexpected(ExecutionEngineError::NothingToModify);
            }
            return with_open_order(command.client_order_id, [&](ExecutionClient& client, const Order& order) -> std::expected<void, ExecutionEngineError> {
                if (_check != nullptr && !_check->allow_modify(order, command)) {
                    return std::unexpected(ExecutionEngineError::RiskDenied);
                }
                client.modify(order, command);
                return {};
            });
        }

        // Asks the client that has the order to cancel it.
        [[nodiscard]]
        std::expected<void, ExecutionEngineError> cancel(const ClientOrderId& id) {
            return with_open_order(id, [](ExecutionClient& client, const Order& order) -> std::expected<void, ExecutionEngineError> {
                client.cancel(order);
                return {};
            });
        }

        // ---- What clients report ------------------------------------------------------------

        // Applies `event` to its order, and a fill to its position too, telling their listeners.
        // False if no order has its client id, or the order refused it.
        [[nodiscard]]
        bool process(const OrderEvent& event) {
            const auto it = _orders.find(client_order_id_of(event));
            if (it == _orders.end()) {
                ++_stats.events;
                ++_stats.unknown;
                return false;
            }
            return apply(it->second, event);
        }

        // The venue's view of a position: seeds the engine's when it has none, and is checked
        // against it when it has. False for an instrument not loaded.
        [[nodiscard]]
        bool process(const PositionSnapshot& snapshot) {
            const auto kept = _positions.find(snapshot.instrument_id);
            if (kept == _positions.end()) {
                return reset_position(snapshot);
            }
            if (!kept->second.matches(snapshot)) {
                ++_stats.position_mismatches;
            }
            return true;
        }

        // Funding the venue charged or paid the position of `payment`'s instrument, which keeps
        // it apart from its profit; every listener is told of the position, as it is no one
        // order's. False, counting it untracked, when no position of the instrument is held
        // here, as when the engine started after the venue's last snapshot of it.
        [[nodiscard]]
        bool process(const FundingPayment& payment) {
            const auto kept = _positions.find(payment.instrument_id);
            if (kept == _positions.end()) {
                ++_stats.untracked;
                return false;
            }
            // A reference, which outlives a rehash a listener's order may cause; an iterator would not.
            Position& position = kept->second;
            if (!position.apply(payment)) {
                ++_stats.refused;
                return false;
            }
            ++_stats.funding_payments;
            for (const auto id: all_listeners()) {
                if (const auto it = _listeners.find(id); it != _listeners.end() && it->second.listener.on_position) {
                    const auto on_position = it->second.listener.on_position;
                    on_position(position);
                }
            }
            return true;
        }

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
        bool process(const std::string_view venue, const std::span<const AccountBalance> balances) {
            Account& account = account_of(venue);
            bool taken = true;
            for (const AccountBalance& balance: balances) {
                const std::string_view currency = balance.currency().symbol();
                account.balances.insert_or_assign(Name(currency), Reported{.balance = balance, .at = _clock.now()});
                bool shared = false;
                const Instrument* pair = pair_holding(venue, currency, shared);
                if (pair == nullptr && !shared) {
                    continue; // a quote currency, or one no pair here has
                }
                const auto reserved = account.reserves.find(currency);
                const auto snapshot = pair ? holding(spec_of(*pair), balance, reserved == account.reserves.end() ? std::nullopt : std::optional(reserved->second))
                                           : std::nullopt;
                if (!snapshot) {
                    ++_stats.untracked;
                    taken = false;
                    continue;
                }
                const auto kept = _positions.find(snapshot->instrument_id);
                if (kept == _positions.end()) {
                    taken = seed(*snapshot) && taken;
                } else if (!has_open_order(snapshot->instrument_id) && !kept->second.matches(*snapshot)) {
                    ++_stats.position_mismatches;
                }
            }
            return taken;
        }

        // Sets the engine's position to the venue's, as after fills were missed; false for one
        // that does not fit its instrument, or of one not loaded.
        [[nodiscard]]
        bool reset_position(const PositionSnapshot& snapshot) {
            const Instrument* instrument = _instruments.find(snapshot.instrument_id);
            auto position = instrument ? Position::from(*instrument, snapshot) : std::nullopt;
            if (!position) {
                ++_stats.untracked;
                return false;
            }
            const Position& kept = _positions.insert_or_assign(snapshot.instrument_id, std::move(*position)).first->second;
            notify_position(std::nullopt, kept);
            return true;
        }

        // ---- Orders and positions -----------------------------------------------------------

        [[nodiscard]]
        const Order* order(const ClientOrderId& id) const {
            const auto it = _orders.find(id);
            return it == _orders.end() ? nullptr : &it->second.order;
        }

        // Who submitted the order; nothing for one not known.
        [[nodiscard]]
        std::optional<std::string_view> owner(const ClientOrderId& id) const {
            const auto it = _orders.find(id);
            return it == _orders.end() ? std::nullopt : std::optional<std::string_view>(it->second.owner);
        }

        // The open orders, of `owner` if given, by client id.
        [[nodiscard]]
        std::vector<const Order*> open_orders(const std::optional<std::string_view> owner = std::nullopt) const {
            std::vector<const Order*> out;
            for (const auto& [id, entry]: _orders) {
                if (entry.order.is_open() && (!owner || entry.owner == *owner)) {
                    out.push_back(&entry.order);
                }
            }
            std::ranges::sort(out, {}, [](const Order* order) { return order->client_order_id(); });
            return out;
        }

        [[nodiscard]]
        const Position* position(const InstrumentId& id) const {
            const auto it = _positions.find(id);
            return it == _positions.end() ? nullptr : &it->second;
        }

        // The balance of `currency` the client of `venue` last reported; null if none was.
        [[nodiscard]]
        const AccountBalance* balance(const std::string_view venue, const std::string_view currency) const {
            const auto account = _accounts.find(venue);
            if (account == _accounts.end()) {
                return nullptr;
            }
            const auto it = account->second.balances.find(currency);
            return it == account->second.balances.end() ? nullptr : &it->second.balance;
        }

        // When the balance of `currency` on `venue` was last reported, by the engine's clock;
        // nothing if it never was. An order submitted since is not in what it has locked.
        [[nodiscard]]
        std::optional<std::chrono::milliseconds> balance_reported_at(const std::string_view venue, const std::string_view currency) const {
            const auto account = _accounts.find(venue);
            if (account == _accounts.end()) {
                return std::nullopt;
            }
            const auto it = account->second.balances.find(currency);
            return it == account->second.balances.end() ? std::nullopt : std::optional(it->second.at);
        }

        // Keeps `amount` of `currency` on `venue` out of what the balances say the pairs hold:
        // coins of the account that are not the strategies', which would otherwise be taken
        // for a position of theirs, and closed with it. Replaces the reserve set before, and
        // outlasts reset(); for the balances reported from then on. False, setting nothing,
        // below zero.
        [[nodiscard]]
        bool set_reserve(const std::string_view venue, const std::string_view currency, const Money<> amount) {
            if (amount.raw() < 0) {
                return false;
            }
            account_of(venue).reserves.insert_or_assign(Name(currency), amount);
            return true;
        }

        // The reserve set of `currency` on `venue`; nothing if none was.
        [[nodiscard]]
        std::optional<Money<>> reserve(const std::string_view venue, const std::string_view currency) const {
            const auto account = _accounts.find(venue);
            if (account == _accounts.end()) {
                return std::nullopt;
            }
            const auto it = account->second.reserves.find(currency);
            return it == account->second.reserves.end() ? std::nullopt : std::optional(it->second);
        }

        // Forgets the closed orders; how many.
        std::size_t forget_closed() {
            return std::erase_if(_orders, [](const auto& entry) { return entry.second.order.is_closed(); });
        }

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
            std::chrono::milliseconds at{};
        };

        // The balances a venue's client reported, and the reserves set, by currency.
        struct Account final {
            CStringMap<Reported> balances;
            CStringMap<Money<>> reserves;
        };

        struct Listener final {
            std::optional<std::string> owner; // of every order, if none
            OrderListener listener;
        };

        Listening add_listener(std::optional<std::string> owner, OrderListener listener) {
            const std::uint64_t id = _next_listener++;
            _listeners.emplace(id, Listener{.owner = std::move(owner), .listener = std::move(listener)});
            return Listening(this, id);
        }

        [[nodiscard]]
        ExecutionClient* route(const std::optional<std::string_view> client_id, const std::string_view venue) const {
            if (client_id) {
                return client(*client_id);
            }
            if (const auto it = _venue_routing.find(venue); it != _venue_routing.end()) {
                return client(it->second.view());
            }
            return _default_client ? client(_default_client->view()) : nullptr;
        }

        template<typename Ask>
        std::expected<void, ExecutionEngineError> with_open_order(const ClientOrderId& id, Ask&& ask) {
            if (_state != ComponentState::Running) {
                return std::unexpected(ExecutionEngineError::InvalidState);
            }
            const auto it = _orders.find(id);
            if (it == _orders.end()) {
                return std::unexpected(ExecutionEngineError::UnknownOrder);
            }
            if (!it->second.order.is_open()) {
                return std::unexpected(ExecutionEngineError::OrderClosed);
            }
            ExecutionClient* owner = client(it->second.client_id.view());
            if (owner == nullptr) {
                return std::unexpected(ExecutionEngineError::NoClient); // deregistered since
            }
            return ask(*owner, it->second.order);
        }

        // Applies `event` to the order of `entry`, and a fill to its position. A fill the order
        // refuses still moved the venue's position, unless it is one the order had already.
        bool apply(Entry& entry, const OrderEvent& event) {
            ++_stats.events;
            const auto applied = entry.order.apply(event);
            const OrderFilled* fill = std::get_if<OrderFilled>(&event);
            if (!applied) {
                ++_stats.refused;
                if (fill == nullptr || applied.error() == OrderError::DuplicateFill) {
                    return false;
                }
            } else {
                notify_event(entry, event);
            }
            if (fill != nullptr) {
                apply_fill(entry.owner, *fill);
            }
            return applied.has_value();
        }

        void apply_fill(const std::string& owner, const OrderFilled& fill) {
            const Instrument* instrument = _instruments.find(fill.instrument_id);
            if (instrument == nullptr) {
                ++_stats.untracked;
                return;
            }
            auto kept = _positions.find(fill.instrument_id);
            if (kept == _positions.end()) {
                kept = _positions.emplace(fill.instrument_id, Position::of(*instrument)).first;
            }
            Position& position = kept->second;
            if (!position.apply(fill)) {
                ++_stats.refused;
                return;
            }
            notify_position(owner, position);
        }

        // What is kept of the account on `venue`, made if new.
        Account& account_of(const std::string_view venue) {
            if (const auto it = _accounts.find(venue); it != _accounts.end()) {
                return it->second;
            }
            return _accounts.emplace(std::string(venue), Account{}).first->second;
        }

        // The one pair of `venue`, or of any if it is empty, loaded whose base currency is
        // `currency`; null if there is none, or `shared` is set, more than one.
        [[nodiscard]]
        const Instrument* pair_holding(const std::string_view venue, const std::string_view currency, bool& shared) const {
            const Instrument* found = nullptr;
            for (const Instrument& instrument: _instruments.all()) {
                const auto* pair = std::get_if<CurrencyPair>(&instrument);
                if (pair == nullptr || pair->base_currency().symbol() != currency || (!venue.empty() && pair->spec().id().venue() != venue)) {
                    continue;
                }
                if (found != nullptr) {
                    shared = true;
                    return nullptr;
                }
                found = &instrument;
            }
            return found;
        }

        // `balance` of the base currency of the pair of `spec`, less `reserve`, as a snapshot of
        // its position, with no entry price: flat if the reserve is all of it or more. Nothing
        // below zero, which is borrowed, or if it does not fit.
        [[nodiscard]]
        std::optional<PositionSnapshot> holding(const InstrumentSpec& spec, const AccountBalance& balance, const std::optional<Money<>> reserve) const {
            const Money<> total = balance.total();
            if (total.raw() < 0) {
                return std::nullopt;
            }
            const auto held = reserve ? checked_add_finer(total, -*reserve) : std::optional(total);
            if (!held) {
                return std::nullopt;
            }
            auto raw = static_cast<FixedValue>(std::max<SignedFixedValue>(held->raw(), 0));
            const FixedPrecision from = held->precision();
            const FixedPrecision to = spec.size_precision();
            if (from > to) {
                // Toward zero: what is finer than the size is dust no order can sell.
                const std::size_t drop = from - to;
                raw = drop < std::size(details::POW10_U64) ? raw / details::POW10_U64[drop] : 0;
            } else if (!details::scale_by_pow10(raw, to - from)) {
                return std::nullopt;
            }
            const auto now = _clock.now();
            return PositionSnapshot{.instrument_id = spec.id(), .side = raw == 0 ? PositionSide::Flat : PositionSide::Long,
                                    .quantity = Quantity<>(raw, to), .ts_venue = now, .ts_local = now};
        }

        // Seeds the position of `snapshot`, made of a balance, at the reference price if it
        // holds any; false, counting it untracked, if there is none.
        bool seed(PositionSnapshot snapshot) {
            if (snapshot.side != PositionSide::Flat) {
                snapshot.entry_price = _prices ? _prices(snapshot.instrument_id) : std::nullopt;
                if (!snapshot.entry_price) {
                    ++_stats.untracked;
                    return false;
                }
            }
            return reset_position(snapshot);
        }

        [[nodiscard]]
        bool has_open_order(const InstrumentId& instrument) const {
            return std::ranges::any_of(_orders, [&](const auto& entry) { return entry.second.order.is_open() && entry.second.order.instrument_id() == instrument; });
        }

        // Listener ids matching `owner`: those of every order, and `owner`'s.
        [[nodiscard]]
        std::vector<std::uint64_t> listeners_of(const std::optional<std::string_view> owner) const {
            std::vector<std::uint64_t> out;
            for (const auto& [id, listener]: _listeners) {
                if (!listener.owner || (owner && *listener.owner == *owner)) {
                    out.push_back(id);
                }
            }
            return out;
        }

        // Every listener's id, whoever it listens for.
        [[nodiscard]]
        std::vector<std::uint64_t> all_listeners() const {
            std::vector<std::uint64_t> out;
            out.reserve(_listeners.size());
            for (const auto& [id, listener]: _listeners) {
                out.push_back(id);
            }
            return out;
        }

        // Each listener is looked up as its turn comes, and called through a copy, so that one
        // may end itself or another, or submit, meanwhile.
        void notify_event(const Entry& entry, const OrderEvent& event) {
            for (const auto id: listeners_of(entry.owner)) {
                if (const auto it = _listeners.find(id); it != _listeners.end() && it->second.listener.on_event) {
                    const auto on_event = it->second.listener.on_event;
                    on_event(entry.order, event);
                }
            }
        }

        void notify_position(const std::optional<std::string_view> owner, const Position& position) {
            for (const auto id: listeners_of(owner)) {
                if (const auto it = _listeners.find(id); it != _listeners.end() && it->second.listener.on_position) {
                    const auto on_position = it->second.listener.on_position;
                    on_position(position);
                }
            }
        }

        // Lifecycle hooks may register clients, so they run over a copy.
        [[nodiscard]]
        std::vector<ExecutionClient*> clients_snapshot() const {
            std::vector<ExecutionClient*> out;
            out.reserve(_clients.size());
            for (const auto& [id, client]: _clients) {
                out.push_back(client.get());
            }
            return out;
        }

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

    inline bool ExecutionClient::handle_event(const OrderEvent& event) {
        return _engine != nullptr && _engine->process(event);
    }

    inline bool ExecutionClient::handle_snapshot(const PositionSnapshot& snapshot) {
        return _engine != nullptr && _engine->process(snapshot);
    }

    inline bool ExecutionClient::handle_funding(const FundingPayment& payment) {
        return _engine != nullptr && _engine->process(payment);
    }

    inline bool ExecutionClient::handle_balances(const std::span<const AccountBalance> balances) {
        return _engine != nullptr && _engine->process(_venue ? _venue->view() : std::string_view{}, balances);
    }
}
