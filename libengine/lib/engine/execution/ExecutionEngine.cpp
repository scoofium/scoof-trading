#include "engine/execution/ExecutionEngine.h"

#include <algorithm>
#include <iterator>
#include <variant>

#include "model/instrument/CurrencyPair.h"
#include "model/order/event/OrderFilled.h"
#include "model/order/event/OrderSubmitted.h"
#include "model/position/PositionSide.h"
#include "tools/decimal/FixedValue.h"
#include "tools/decimal/details/MathUtils.h"

namespace scoof {
    ExecutionEngine::~ExecutionEngine() {
        for (auto& [id, client]: _clients) {
            client->_engine = nullptr;
        }
    }

    // ---- Lifecycle ----------------------------------------------------------------------------

    std::expected<void, ExecutionEngineError> ExecutionEngine::start() {
        if (_state == ComponentState::Running) {
            return std::unexpected(ExecutionEngineError::InvalidState);
        }
        _state = ComponentState::Running;
        for (auto* client: clients_snapshot()) {
            client->start();
        }
        return {};
    }

    std::expected<void, ExecutionEngineError> ExecutionEngine::stop() {
        if (_state != ComponentState::Running) {
            return std::unexpected(ExecutionEngineError::InvalidState);
        }
        _state = ComponentState::Stopped;
        for (auto* client: clients_snapshot()) {
            client->stop();
        }
        return {};
    }

    std::expected<void, ExecutionEngineError> ExecutionEngine::reset() {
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

    // ---- Clients ------------------------------------------------------------------------------

    std::expected<void, ExecutionEngineError> ExecutionEngine::register_client(std::unique_ptr<ExecutionClient> client) {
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

    std::expected<void, ExecutionEngineError> ExecutionEngine::register_venue_routing(const std::string_view client_id, const std::string_view venue) {
        const auto it = _clients.find(client_id);
        if (it == _clients.end()) {
            return std::unexpected(ExecutionEngineError::NoClient);
        }
        _venue_routing.insert_or_assign(Name(venue), it->first);
        return {};
    }

    std::expected<void, ExecutionEngineError> ExecutionEngine::set_default_client(const std::string_view client_id) {
        const auto it = _clients.find(client_id);
        if (it == _clients.end()) {
            return std::unexpected(ExecutionEngineError::NoClient);
        }
        _default_client = it->first;
        return {};
    }

    ExecutionClient* ExecutionEngine::client(const std::string_view client_id) const {
        const auto it = _clients.find(client_id);
        return it == _clients.end() ? nullptr : it->second.get();
    }

    // ---- Commands -----------------------------------------------------------------------------

    std::expected<void, ExecutionEngineError> ExecutionEngine::submit(Order order, const std::string_view owner, const std::optional<std::string_view> client_id) {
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
        // An order not yet sent always takes its OrderSubmitted: there is no refusal to count.
        static_cast<void>(apply(entry, OrderSubmitted{.client_order_id = id, .ts_local = _clock.now()}));
        client->submit(entry.order); // may answer before returning
        return {};
    }

    template<typename Ask>
    std::expected<void, ExecutionEngineError> ExecutionEngine::with_open_order(const ClientOrderId& id, Ask&& ask) {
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

    std::expected<void, ExecutionEngineError> ExecutionEngine::modify(const ModifyOrder& command) {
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

    std::expected<void, ExecutionEngineError> ExecutionEngine::cancel(const ClientOrderId& id) {
        return with_open_order(id, [](ExecutionClient& client, const Order& order) -> std::expected<void, ExecutionEngineError> {
            client.cancel(order);
            return {};
        });
    }

    // ---- What clients report ------------------------------------------------------------------

    bool ExecutionEngine::process(const OrderEvent& event) {
        const auto it = _orders.find(client_order_id_of(event));
        if (it == _orders.end()) {
            ++_stats.events;
            ++_stats.unknown;
            return false;
        }
        return apply(it->second, event);
    }

    bool ExecutionEngine::process(const PositionSnapshot& snapshot) {
        const auto kept = _positions.find(snapshot.instrument_id);
        if (kept == _positions.end()) {
            return reset_position(snapshot);
        }
        if (!kept->second.matches(snapshot)) {
            ++_stats.position_mismatches;
        }
        return true;
    }

    bool ExecutionEngine::process(const FundingPayment& payment) {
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

    bool ExecutionEngine::process(const std::string_view venue, const std::span<const AccountBalance> balances) {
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

    bool ExecutionEngine::reset_position(const PositionSnapshot& snapshot) {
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

    // ---- Orders and positions -----------------------------------------------------------------

    const Order* ExecutionEngine::order(const ClientOrderId& id) const {
        const auto it = _orders.find(id);
        return it == _orders.end() ? nullptr : &it->second.order;
    }

    std::optional<std::string_view> ExecutionEngine::owner(const ClientOrderId& id) const {
        const auto it = _orders.find(id);
        return it == _orders.end() ? std::nullopt : std::optional<std::string_view>(it->second.owner);
    }

    std::vector<const Order*> ExecutionEngine::open_orders(const std::optional<std::string_view> owner) const {
        std::vector<const Order*> out;
        for (const auto& [id, entry]: _orders) {
            if (entry.order.is_open() && (!owner || entry.owner == *owner)) {
                out.push_back(&entry.order);
            }
        }
        std::ranges::sort(out, {}, [](const Order* order) { return order->client_order_id(); });
        return out;
    }

    const Position* ExecutionEngine::position(const InstrumentId& id) const {
        const auto it = _positions.find(id);
        return it == _positions.end() ? nullptr : &it->second;
    }

    const AccountBalance* ExecutionEngine::balance(const std::string_view venue, const std::string_view currency) const {
        const auto account = _accounts.find(venue);
        if (account == _accounts.end()) {
            return nullptr;
        }
        const auto it = account->second.balances.find(currency);
        return it == account->second.balances.end() ? nullptr : &it->second.balance;
    }

    std::optional<LocalTime> ExecutionEngine::balance_reported_at(const std::string_view venue, const std::string_view currency) const {
        const auto account = _accounts.find(venue);
        if (account == _accounts.end()) {
            return std::nullopt;
        }
        const auto it = account->second.balances.find(currency);
        return it == account->second.balances.end() ? std::nullopt : std::optional(it->second.at);
    }

    bool ExecutionEngine::set_reserve(const std::string_view venue, const std::string_view currency, const Money amount) {
        if (amount.raw() < 0) {
            return false;
        }
        account_of(venue).reserves.insert_or_assign(Name(currency), amount);
        return true;
    }

    std::optional<Money> ExecutionEngine::reserve(const std::string_view venue, const std::string_view currency) const {
        const auto account = _accounts.find(venue);
        if (account == _accounts.end()) {
            return std::nullopt;
        }
        const auto it = account->second.reserves.find(currency);
        return it == account->second.reserves.end() ? std::nullopt : std::optional(it->second);
    }

    std::size_t ExecutionEngine::forget_closed() {
        return std::erase_if(_orders, [](const auto& entry) { return entry.second.order.is_closed(); });
    }

    // ---- Private ------------------------------------------------------------------------------

    ExecutionEngine::Listening ExecutionEngine::add_listener(std::optional<std::string> owner, OrderListener listener) {
        const std::uint64_t id = _next_listener++;
        _listeners.emplace(id, Listener{.owner = std::move(owner), .listener = std::move(listener)});
        return Listening(this, id);
    }

    ExecutionClient* ExecutionEngine::route(const std::optional<std::string_view> client_id, const std::string_view venue) const {
        if (client_id) {
            return client(*client_id);
        }
        if (const auto it = _venue_routing.find(venue); it != _venue_routing.end()) {
            return client(it->second.view());
        }
        return _default_client ? client(_default_client->view()) : nullptr;
    }

    bool ExecutionEngine::apply(Entry& entry, const OrderEvent& event) {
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

    void ExecutionEngine::apply_fill(const std::string& owner, const OrderFilled& fill) {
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

    ExecutionEngine::Account& ExecutionEngine::account_of(const std::string_view venue) {
        if (const auto it = _accounts.find(venue); it != _accounts.end()) {
            return it->second;
        }
        return _accounts.emplace(std::string(venue), Account{}).first->second;
    }

    const Instrument* ExecutionEngine::pair_holding(const std::string_view venue, const std::string_view currency, bool& shared) const {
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

    std::optional<PositionSnapshot> ExecutionEngine::holding(const InstrumentSpec& spec, const AccountBalance& balance, const std::optional<Money> reserve) const {
        const Money total = balance.total();
        if (total.raw() < 0) {
            return std::nullopt;
        }
        const auto held = reserve ? checked_sub(total, *reserve) : std::optional(total);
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
        return PositionSnapshot{.instrument_id = spec.id(), .side = raw == 0 ? PositionSide::Flat : PositionSide::Long,
                                .quantity = Quantity(raw, to), .ts_local = _clock.now()};
    }

    bool ExecutionEngine::seed(PositionSnapshot snapshot) {
        if (snapshot.side != PositionSide::Flat) {
            snapshot.entry_price = _prices ? _prices(snapshot.instrument_id) : std::nullopt;
            if (!snapshot.entry_price) {
                ++_stats.untracked;
                return false;
            }
        }
        return reset_position(snapshot);
    }

    bool ExecutionEngine::has_open_order(const InstrumentId& instrument) const {
        return std::ranges::any_of(_orders, [&](const auto& entry) { return entry.second.order.is_open() && entry.second.order.instrument_id() == instrument; });
    }

    std::vector<std::uint64_t> ExecutionEngine::listeners_of(const std::optional<std::string_view> owner) const {
        std::vector<std::uint64_t> out;
        for (const auto& [id, listener]: _listeners) {
            if (!listener.owner || (owner && *listener.owner == *owner)) {
                out.push_back(id);
            }
        }
        return out;
    }

    std::vector<std::uint64_t> ExecutionEngine::all_listeners() const {
        std::vector<std::uint64_t> out;
        out.reserve(_listeners.size());
        for (const auto& [id, listener]: _listeners) {
            out.push_back(id);
        }
        return out;
    }

    void ExecutionEngine::notify_event(const Entry& entry, const OrderEvent& event) {
        for (const auto id: listeners_of(entry.owner)) {
            if (const auto it = _listeners.find(id); it != _listeners.end() && it->second.listener.on_event) {
                const auto on_event = it->second.listener.on_event;
                on_event(entry.order, event);
            }
        }
    }

    void ExecutionEngine::notify_position(const std::optional<std::string_view> owner, const Position& position) {
        for (const auto id: listeners_of(owner)) {
            if (const auto it = _listeners.find(id); it != _listeners.end() && it->second.listener.on_position) {
                const auto on_position = it->second.listener.on_position;
                on_position(position);
            }
        }
    }

    std::vector<ExecutionClient*> ExecutionEngine::clients_snapshot() const {
        std::vector<ExecutionClient*> out;
        out.reserve(_clients.size());
        for (const auto& [id, client]: _clients) {
            out.push_back(client.get());
        }
        return out;
    }
}
