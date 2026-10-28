#pragma once

#include <algorithm>
#include <cstddef>
#include <deque>
#include <expected>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

#include "engine/bus/MessageBus.h"
#include "engine/data/ComponentState.h"
#include "engine/data/DataCache.h"
#include "engine/data/DataClient.h"
#include "engine/data/DataCommands.h"
#include "engine/data/DataEngineConfig.h"
#include "engine/data/DataEngineError.h"
#include "engine/data/DataType.h"
#include "engine/data/RequestData.h"
#include "engine/data/SubscriptionInfo.h"
#include "engine/strategy/StrategyValue.h"
#include "model/DataTraits.h"
#include "tools/str/CString.h"
#include "tools/str/CStringMap.h"

namespace scoof {
    // Routes subscriptions and historical requests to data clients, and fans the data they
    // produce out to the cache and the message bus, in the spirit of nautilus_trader's DataEngine.
    //
    // - Live data for type T with key K is published on topic "data.<DataTraits<T>::name>.<K>".
    // - Commands and requests are routed to the explicit client id if given (no fallback), else
    //   to a client that claims their type and key (DataClient::claims), else to the client
    //   registered for the venue, else to the default client.
    // - Subscriptions are reference counted per client: the client is told to subscribe on the
    //   first Subscribe for a (type, key) and to unsubscribe on the matching last Unsubscribe.
    // - Historical requests are answered through the handler given to request(), not the bus.
    template<MarketData... Ts>
    class DataEngine final {
        static_assert(sizeof...(Ts) > 0, "DataEngine needs at least one data type");
        static_assert(distinct_types<Ts...>(), "DataEngine data types must be distinct");
        static_assert(detail::distinct_names<Ts...>(), "DataTraits names must be non-empty and distinct");

    public:
        using Data             = std::variant<Ts...>;
        // The node's bus: the market data, and what strategies show of themselves on it.
        using Bus              = MessageBus<Ts..., StrategyValue>;
        using DataType         = scoof::DataType<Ts...>;
        using Client           = DataClient<Ts...>;
        using Subscribe        = SubscribeData<Ts...>;
        using Unsubscribe      = UnsubscribeData<Ts...>;
        using Command          = DataCommand<Ts...>;
        using DataRequest      = RequestData<Ts...>;
        using RequestId        = DataRequestId;
        using ResponseHandler  = std::function<void(RequestId id, std::span<const Data> data)>;
        using SubscriptionInfo = scoof::SubscriptionInfo<Ts...>;

        explicit DataEngine(Bus& bus, const DataEngineConfig config = {}) noexcept:
            _bus(bus),
            _cache(config.cache_capacity, config.validate_data_sequence) {}

        DataEngine(const DataEngine&) = delete;
        DataEngine& operator=(const DataEngine&) = delete;

        ~DataEngine() {
            for (auto& [id, entry]: _clients) {
                entry.client->_engine = nullptr;
            }
        }

        // Bus topic the data of `type` with `key` is published on.
        [[nodiscard]]
        static std::string topic(const DataType type, const std::string_view key) {
            return type.topic(key);
        }

        template<typename T> requires one_of<T, Ts...>
        [[nodiscard]]
        static std::string topic(const std::string_view key) {
            return DataType::template of<T>().topic(key);
        }

        // ---- Lifecycle ----------------------------------------------------------------------

        [[nodiscard]]
        ComponentState state() const noexcept {
            return _state;
        }

        // Starts every registered client. Allowed from Ready and Stopped.
        [[nodiscard]]
        std::expected<void, DataEngineError> start() {
            if (_state == ComponentState::Running) {
                return std::unexpected(DataEngineError::InvalidState);
            }

            _state = ComponentState::Running;
            for (auto* client: clients_snapshot()) {
                client->start();
            }
            return {};
        }

        // Stops every registered client. Allowed from Running.
        [[nodiscard]]
        std::expected<void, DataEngineError> stop() {
            if (_state != ComponentState::Running) {
                return std::unexpected(DataEngineError::InvalidState);
            }

            _state = ComponentState::Stopped;
            for (auto* client: clients_snapshot()) {
                client->stop();
            }
            return {};
        }

        // Resets every client and forgets subscriptions, pending requests, the cache and the
        // counters; clients and routing stay. Not allowed while running or while data is being
        // published. Request ids keep increasing, so a late response to a forgotten request is rejected.
        [[nodiscard]]
        std::expected<void, DataEngineError> reset() {
            if (_state == ComponentState::Running || _publish_depth != 0) {
                return std::unexpected(DataEngineError::InvalidState);
            }

            for (auto& [id, entry]: _clients) {
                entry.subscriptions.clear();
            }
            _pending.clear();
            _cache.clear();
            _counters = {};
            _state = ComponentState::Ready;
            for (auto* client: clients_snapshot()) {
                client->reset();
            }
            return {};
        }

        // ---- Clients ------------------------------------------------------------------------

        // Takes ownership of `client`, routes its venue (if any) to it, and starts it if the engine runs.
        [[nodiscard]]
        std::expected<void, DataEngineError> register_client(std::unique_ptr<Client> client) {
            if (!client) {
                return std::unexpected(DataEngineError::NoClient);
            }

            const auto [it, inserted] = _clients.try_emplace(client->_id);
            if (!inserted) {
                return std::unexpected(DataEngineError::DuplicateClient);
            }

            Client& registered = *client;
            registered._engine = this;
            it->second.client = std::move(client);
            if (registered._venue) {
                _venue_routing.insert_or_assign(*registered._venue, it->first);
            }
            if (_state == ComponentState::Running) {
                registered.start();
            }
            return {};
        }

        // Detaches the client and hands it back (null if unknown) without stopping it. Its routes,
        // subscriptions and pending requests are dropped; the handlers of those requests never run.
        [[nodiscard]]
        std::unique_ptr<Client> deregister_client(const std::string_view client_id) {
            const auto it = _clients.find(client_id);
            if (it == _clients.end()) {
                return nullptr;
            }

            const Name id = it->first; // `client_id` may view the key erased below
            auto client = std::move(it->second.client);
            _clients.erase(it);
            client->_engine = nullptr;

            std::erase_if(_venue_routing, [&](const auto& route) { return route.second == id; });
            std::erase_if(_pending, [&](const auto& pending) { return pending.second.client_id == id; });
            if (_default_client == id) {
                _default_client.reset();
            }
            return client;
        }

        // Routes commands and requests for `venue` to the client; replaces any earlier route.
        [[nodiscard]]
        std::expected<void, DataEngineError> register_venue_routing(const std::string_view client_id, const std::string_view venue) {
            const auto it = _clients.find(client_id);
            if (it == _clients.end()) {
                return std::unexpected(DataEngineError::NoClient);
            }

            if (const auto route = _venue_routing.find(venue); route != _venue_routing.end()) {
                route->second = it->first;
            } else {
                _venue_routing.try_emplace(Name(venue), it->first);
            }
            return {};
        }

        // Routes whatever names neither a client nor a routed venue to this client.
        [[nodiscard]]
        std::expected<void, DataEngineError> set_default_client(const std::string_view client_id) {
            const auto it = _clients.find(client_id);
            if (it == _clients.end()) {
                return std::unexpected(DataEngineError::NoClient);
            }

            _default_client = it->first;
            return {};
        }

        [[nodiscard]]
        Client* client(const std::string_view client_id) const noexcept {
            const auto it = _clients.find(client_id);
            return it == _clients.end() ? nullptr : it->second.client.get();
        }

        [[nodiscard]]
        std::optional<std::string_view> default_client() const noexcept {
            if (!_default_client) {
                return std::nullopt;
            }

            return _default_client->view();
        }

        // Registered client ids, sorted.
        [[nodiscard]]
        std::vector<std::string> registered_clients() const {
            std::vector<std::string> result;
            result.reserve(_clients.size());
            for (const auto& [id, entry]: _clients) {
                result.emplace_back(id.view());
            }
            std::ranges::sort(result);
            return result;
        }

        // ---- Commands -----------------------------------------------------------------------

        [[nodiscard]]
        std::expected<void, DataEngineError> execute(const Command& command) {
            ++_counters.commands;
            return std::visit([this](const auto& cmd) { return this->handle(cmd); }, command);
        }

        // Total Subscribe count for (type, key) that is not yet matched by an Unsubscribe, over all clients.
        [[nodiscard]]
        std::size_t subscription_count(const DataType type, const std::string_view key) const {
            return type.with_topic(key, [this](const std::string_view topic) {
                std::size_t total = 0;
                for (const auto& [id, entry]: _clients) {
                    if (const auto it = entry.subscriptions.find(topic); it != entry.subscriptions.end()) {
                        total += it->second.count;
                    }
                }
                return total;
            });
        }

        // Active subscriptions, sorted by client id, then type, then key.
        [[nodiscard]]
        std::vector<SubscriptionInfo> subscriptions() const {
            std::vector<SubscriptionInfo> result;
            for (const auto& [id, entry]: _clients) {
                for (const auto& [name, sub]: entry.subscriptions) {
                    result.push_back(SubscriptionInfo{id, sub.type, sub.key, sub.count});
                }
            }
            std::ranges::sort(result, {}, [](const SubscriptionInfo& s) { return std::tie(s.client_id, s.type, s.key); });
            return result;
        }

        // ---- Data ---------------------------------------------------------------------------

        // Caches `data` and publishes it on its topic. Returns false if the sequence check dropped it.
        // Data is accepted whether or not anything subscribed to it, and in any lifecycle state.
        template<typename T> requires one_of<T, Ts...>
        [[nodiscard]]
        bool process(const T& item) {
            ++_counters.data;
            const auto* entry = _cache.add(item);
            if (entry == nullptr) {
                ++_counters.dropped;
                return false;
            }

            const PublishGuard guard(_publish_depth);
            _bus.publish(entry->topic, item); // having no subscribers is fine
            return true;
        }

        [[nodiscard]]
        bool process(const Data& data) {
            return std::visit([this](const auto& item) { return this->process(item); }, data);
        }

        // ---- Requests -----------------------------------------------------------------------

        // Forwards the request to its client; `handler` runs once when the client answers.
        [[nodiscard]]
        std::expected<RequestId, DataEngineError> request(const DataRequest& request, ResponseHandler handler) {
            ++_counters.requests;
            auto* entry = route(request.client_id, request.venue, request.type, request.key.view());
            if (entry == nullptr) {
                return std::unexpected(DataEngineError::NoClient);
            }

            const RequestId id = _next_request_id++;
            Client& client = *entry->client;
            _pending.try_emplace(id, std::move(handler), client._id);
            client.request(id, request); // may answer before returning
            return id;
        }

        // Hands `data` to the handler of request `id`. Returns false if `id` is not pending.
        [[nodiscard]]
        bool response(const RequestId id, const std::span<const Data> data) {
            ++_counters.responses;
            const auto it = _pending.find(id);
            if (it == _pending.end()) {
                return false;
            }

            const auto handler = std::move(it->second.handler);
            _pending.erase(it); // before the handler, which may issue new requests
            if (handler) {
                handler(id, data);
            }
            return true;
        }

        [[nodiscard]]
        std::size_t pending_requests() const noexcept {
            return _pending.size();
        }

        // ---- Cache --------------------------------------------------------------------------

        // Most recent accepted item of type T for `key`, or null.
        template<typename T> requires one_of<T, Ts...>
        [[nodiscard]]
        const T* last(const std::string_view key) const {
            return _cache.template last<T>(key);
        }

        // Up to cache_capacity recent items of type T for `key`, oldest first.
        template<typename T> requires one_of<T, Ts...>
        [[nodiscard]]
        const std::deque<T>& history(const std::string_view key) const {
            return _cache.template history<T>(key);
        }

        // ---- Counters -----------------------------------------------------------------------

        [[nodiscard]]
        std::size_t command_count() const noexcept {
            return _counters.commands;
        }

        [[nodiscard]]
        std::size_t data_count() const noexcept {
            return _counters.data;
        }

        [[nodiscard]]
        std::size_t request_count() const noexcept {
            return _counters.requests;
        }

        [[nodiscard]]
        std::size_t response_count() const noexcept {
            return _counters.responses;
        }

        // Data rejected by the sequence check.
        [[nodiscard]]
        std::size_t dropped_count() const noexcept {
            return _counters.dropped;
        }

    private:
        // Client ids, venues, keys and topics: immutable, inline up to 14 characters, and copied
        // from one table to another without allocating.
        using Name = CString<>;

        template<typename V>
        using NameMap = CStringMap<V>;

        struct Subscription {
            explicit Subscription(const DataType type, Name key) noexcept:
                type(type),
                key(std::move(key)) {}

            DataType type;
            Name key;
            std::size_t count{};
        };

        struct ClientEntry {
            std::unique_ptr<Client> client;
            NameMap<Subscription> subscriptions; // by topic
        };

        struct PendingRequest {
            explicit PendingRequest(ResponseHandler handler, Name client_id) noexcept:
                handler(std::move(handler)),
                client_id(std::move(client_id)) {}

            ResponseHandler handler;
            Name client_id;
        };

        struct Counters {
            std::size_t commands{};
            std::size_t data{};
            std::size_t requests{};
            std::size_t responses{};
            std::size_t dropped{};
        };

        // Counts nested publishes so reset() cannot free a topic a publish still views.
        class PublishGuard final {
        public:
            explicit PublishGuard(std::size_t& depth) noexcept:
                _depth(depth) {
                ++_depth;
            }

            ~PublishGuard() {
                --_depth;
            }

            PublishGuard(const PublishGuard&) = delete;
            PublishGuard& operator=(const PublishGuard&) = delete;

        private:
            std::size_t& _depth;
        };

        [[nodiscard]]
        std::expected<void, DataEngineError> handle(const Subscribe& cmd) {
            auto* entry = route(cmd.client_id, cmd.venue, cmd.type, cmd.key.view());
            if (entry == nullptr) {
                return std::unexpected(DataEngineError::NoClient);
            }

            // The topic is composed on the stack; only a new subscription stores it.
            auto& subscriptions = entry->subscriptions;
            auto& sub = cmd.type.with_topic(cmd.key, [&](const std::string_view topic) -> Subscription& {
                if (const auto it = subscriptions.find(topic); it != subscriptions.end()) {
                    return it->second;
                }
                return subscriptions.try_emplace(Name(topic), cmd.type, cmd.key).first->second;
            });
            if (++sub.count == 1) {
                entry->client->subscribe(cmd.type, cmd.key.view());
            }
            return {};
        }

        [[nodiscard]]
        std::expected<void, DataEngineError> handle(const Unsubscribe& cmd) {
            auto* entry = route(cmd.client_id, cmd.venue, cmd.type, cmd.key.view());
            if (entry == nullptr) {
                return std::unexpected(DataEngineError::NoClient);
            }

            const auto it = cmd.type.with_topic(cmd.key, [&](const std::string_view topic) { return entry->subscriptions.find(topic); });
            if (it == entry->subscriptions.end()) {
                return std::unexpected(DataEngineError::NotSubscribed);
            }

            if (--it->second.count == 0) {
                entry->subscriptions.erase(it);
                entry->client->unsubscribe(cmd.type, cmd.key.view());
            }
            return {};
        }

        [[nodiscard]]
        ClientEntry* find_client(const std::string_view client_id) noexcept {
            const auto it = _clients.find(client_id);
            return it == _clients.end() ? nullptr : &it->second;
        }

        [[nodiscard]]
        ClientEntry* route(const std::optional<Name>& client_id, const std::optional<Name>& venue, const DataType type, const std::string_view key) {
            if (client_id) {
                return find_client(*client_id);
            }
            for (auto& [id, entry]: _clients) {
                if (entry.client->claims(type, key)) {
                    return &entry;
                }
            }
            if (venue) {
                if (const auto it = _venue_routing.find(*venue); it != _venue_routing.end()) {
                    return find_client(it->second);
                }
            }
            return _default_client ? find_client(*_default_client) : nullptr;
        }

        // Lifecycle hooks may register clients (rehashing the map), so they run over a copy.
        [[nodiscard]]
        std::vector<Client*> clients_snapshot() const {
            std::vector<Client*> result;
            result.reserve(_clients.size());
            for (const auto& [id, entry]: _clients) {
                result.push_back(entry.client.get());
            }
            return result;
        }

        Bus& _bus;
        ComponentState _state{ComponentState::Ready};

        NameMap<ClientEntry> _clients;
        NameMap<Name> _venue_routing; // venue -> client id
        std::optional<Name> _default_client;

        std::unordered_map<RequestId, PendingRequest> _pending;
        RequestId _next_request_id{1};

        DataCache<Ts...> _cache;
        std::size_t _publish_depth{};

        Counters _counters;
    };
}
