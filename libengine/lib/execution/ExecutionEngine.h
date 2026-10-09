#pragma once

#include <algorithm>
#include <cstdint>
#include <expected>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

#include "data/ComponentState.h"
#include "domain/Identifier.h"
#include "domain/InstrumentId.h"
#include "execution/ExecutionEngineError.h"
#include "execution/PreTradeCheck.h"
#include "instrument/Instruments.h"
#include "order/ModifyOrder.h"
#include "order/Order.h"
#include "order/OrderEvent.h"
#include "position/Position.h"
#include "position/PositionSnapshot.h"
#include "str/CString.h"
#include "str/CStringMap.h"
#include "time/Clock.h"

namespace scoof {
    class ExecutionEngine;

    // Adapter to one venue's trading: it sends the orders the engine routes to it, and feeds
    // back, with handle_event(), what the venue does with them, and with handle_snapshot() the
    // positions the venue reports. Subclass it; the engine owns it from register_client().
    class ExecutionClient {
    public:
        explicit ExecutionClient(const std::string_view id, const std::optional<std::string_view> venue = std::nullopt):
            _id(id),
            _venue(venue) {}

        virtual ~ExecutionClient() = default;

        ExecutionClient(const ExecutionClient&) = delete;
        ExecutionClient& operator=(const ExecutionClient&) = delete;

        [[nodiscard]]
        std::string_view id() const noexcept {
            return _id.view();
        }

        // The venue it is routed for by default, if any.
        [[nodiscard]]
        std::optional<std::string_view> venue() const noexcept {
            return _venue ? std::optional(_venue->view()) : std::nullopt;
        }

        virtual void start() = 0;
        virtual void stop() = 0;
        virtual void reset() = 0;

        // Sends `order`, submitted already, to the venue. Answer, now or later, with
        // handle_event(): OrderAccepted or OrderRejected, then its fills, and so on.
        virtual void submit(const Order& order) = 0;

        // Asks the venue for `command`'s terms for `order`, which is open; OrderUpdated answers.
        virtual void modify(const Order& order, const ModifyOrder& command) = 0;

        // Asks the venue to cancel `order`, which is open; OrderCanceled answers.
        virtual void cancel(const Order& order) = 0;

    protected:
        // Passes `event` of an order on to the engine; false if it refused it, or the client is
        // detached.
        bool handle_event(const OrderEvent& event);

        // Passes the venue's view of a position on to the engine.
        bool handle_snapshot(const PositionSnapshot& snapshot);

    private:
        friend class ExecutionEngine;

        CString<> _id;
        std::optional<CString<>> _venue;
        ExecutionEngine* _engine = nullptr;
    };

    // What an owner of orders, a strategy, is told of them: each event an order took, with the
    // order as it is after it, and each position its fills moved.
    struct OrderListener final {
        std::function<void(const Order& order, const OrderEvent& event)> on_event{};
        std::function<void(const Position& position)> on_position{};
    };

    // What the execution engine has seen, for monitoring.
    struct ExecutionStats final {
        std::uint64_t orders = 0;              // submitted
        std::uint64_t events = 0;              // of orders, taken or refused
        std::uint64_t refused = 0;             // events an order or position refused, as out of turn
        std::uint64_t unknown = 0;             // events of no order known here: placed elsewhere
        std::uint64_t untracked = 0;           // fills and positions of an instrument not loaded
        std::uint64_t position_mismatches = 0; // the venue's positions that differ from those the fills made
    };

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
    //   mode: moved by every fill, and checked against the venue's snapshots.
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
            apply(entry, OrderSubmitted{.client_order_id = id, .ts_event = now, .ts_init = now});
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

        // Sets the engine's position to the venue's, as after fills were missed; false for one
        // that does not fit its instrument, or of one not loaded.
        [[nodiscard]]
        bool reset_position(const PositionSnapshot& snapshot) {
            const Instrument* instrument = _instruments.find(snapshot.instrument_id);
            auto position = instrument ? Position::from(spec_of(*instrument), snapshot) : std::nullopt;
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
            Position& position = _positions.try_emplace(fill.instrument_id, spec_of(*instrument)).first->second;
            if (!position.apply(fill)) {
                ++_stats.refused;
                return;
            }
            notify_position(owner, position);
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

        CStringMap<std::unique_ptr<ExecutionClient>> _clients;
        CStringMap<Name> _venue_routing; // venue -> client id
        std::optional<Name> _default_client;

        std::unordered_map<ClientOrderId, Entry> _orders;
        std::unordered_map<InstrumentId, Position> _positions;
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
}
