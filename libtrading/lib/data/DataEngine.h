#pragma once

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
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

#include "DataTraits.h"
#include "bus/MessageBus.h"
#include "tools/StringMap.h"

namespace scoof {
    enum class DataEngineError: std::uint8_t {
        NoClient,         ///< nothing to route the command or request to
        DuplicateClient,  ///< a client with this id is already registered
        NotSubscribed,    ///< unsubscribe without a matching subscribe on the routed client
        InvalidState,     ///< the lifecycle transition is not allowed from the current state
    };

    enum class ComponentState: std::uint8_t {
        Ready,
        Running,
        Stopped,
    };

    struct DataEngineConfig {
        /// Recent items the cache keeps per (type, key), oldest dropped first; 0 disables the history.
        std::size_t cache_capacity{1024};
        /// Drops data whose ts_event is older than the last one accepted for the same (type, key).
        bool validate_data_sequence{false};
    };

    /**
     * Routes subscriptions and historical requests to data clients, and fans the data they
     * produce out to the cache and the message bus, in the spirit of nautilus_trader's DataEngine.
     *
     * - Live data for type T with key K is published on topic "data.<DataTraits<T>::name>.<K>".
     * - Commands and requests are routed to the explicit client id if given (no fallback), else
     *   to the client registered for the venue, else to the default client.
     * - Subscriptions are reference counted per client: the client is told to subscribe on the
     *   first Subscribe for a (type, key) and to unsubscribe on the matching last Unsubscribe.
     * - Historical requests are answered through the handler given to request(), not the bus.
     */
    template<MarketData... Ts>
    class DataEngine final {
        static_assert(sizeof...(Ts) > 0, "DataEngine needs at least one data type");
        static_assert(detail::distinct_types<Ts...>(), "DataEngine data types must be distinct");
        static_assert(detail::distinct_names<Ts...>(), "DataTraits names must be non-empty and distinct");

        template<typename T>
        static constexpr bool is_data_type = (std::same_as<T, Ts> || ...);

        static constexpr std::array<std::string_view, sizeof...(Ts)> NAMES{std::string_view(DataTraits<Ts>::name)...};

        template<typename T>
        static constexpr std::size_t index_of() noexcept {
            constexpr std::array<bool, sizeof...(Ts)> same{std::same_as<T, Ts>...};
            return static_cast<std::size_t>(std::ranges::find(same, true) - same.begin());
        }

    public:
        using Data = std::variant<Ts...>;
        using Bus = MessageBus<Data>;
        using RequestId = std::uint64_t;
        using ResponseHandler = std::function<void(RequestId id, std::span<const Data> data)>;

        /// Runtime tag of one of the engine's data types.
        class DataType final {
        public:
            template<typename T> requires is_data_type<T>
            [[nodiscard]]
            static constexpr DataType of() noexcept {
                return DataType(index_of<T>());
            }

            [[nodiscard]]
            static constexpr DataType of(const Data& data) noexcept {
                return DataType(data.index());
            }

            template<typename T>
            [[nodiscard]]
            constexpr bool is() const noexcept {
                return _index == index_of<T>();
            }

            /// Index of the type in the engine's Data variant.
            [[nodiscard]]
            constexpr std::size_t index() const noexcept {
                return _index;
            }

            [[nodiscard]]
            constexpr std::string_view name() const noexcept {
                return NAMES[_index];
            }

            friend constexpr bool operator==(DataType, DataType) noexcept = default;
            friend constexpr auto operator<=>(DataType, DataType) noexcept = default;

        private:
            explicit constexpr DataType(const std::size_t index) noexcept:
                _index(index) {}

            std::size_t _index;
        };

        struct Subscribe {
            DataType type;
            std::string key;
            std::optional<std::string> client_id{};
            std::optional<std::string> venue{};
        };

        struct Unsubscribe {
            DataType type;
            std::string key;
            std::optional<std::string> client_id{};
            std::optional<std::string> venue{};
        };

        using Command = std::variant<Subscribe, Unsubscribe>;

        struct DataRequest {
            DataType type;
            std::string key;
            std::optional<std::chrono::milliseconds> start{};
            std::optional<std::chrono::milliseconds> end{};
            std::optional<std::size_t> limit{};
            std::optional<std::string> client_id{};
            std::optional<std::string> venue{};
        };

        struct SubscriptionInfo {
            std::string client_id;
            DataType type;
            std::string key;
            std::size_t count;

            friend bool operator==(const SubscriptionInfo&, const SubscriptionInfo&) = default;
        };

        /**
         * Adapter to one data source. Subclass it, override the hooks, and feed what arrives back
         * with handle_data() / handle_response(). The engine owns it from register_client() until
         * deregister_client() hands it back.
         */
        class Client {
        public:
            explicit Client(std::string id, std::optional<std::string> venue = std::nullopt) noexcept:
                _id(std::move(id)),
                _venue(std::move(venue)) {}

            virtual ~Client() = default;

            Client(const Client&) = delete;
            Client& operator=(const Client&) = delete;

            [[nodiscard]]
            std::string_view id() const noexcept {
                return _id;
            }

            /// Venue this client is routed for by default, if any.
            [[nodiscard]]
            const std::optional<std::string>& venue() const noexcept {
                return _venue;
            }

            /// True between register_client() and deregister_client().
            [[nodiscard]]
            bool is_registered() const noexcept {
                return _engine != nullptr;
            }

            virtual void start() {}
            virtual void stop() {}
            virtual void reset() {}

            virtual void subscribe(DataType type, std::string_view key) = 0;
            virtual void unsubscribe(DataType type, std::string_view key) = 0;
            /// Answer, now or later, with handle_response(id, ...).
            virtual void request(RequestId id, const DataRequest& request) = 0;

        protected:
            /// Pushes live data into the engine. Returns false if it was dropped or the client is detached.
            bool handle_data(const Data& data) {
                return _engine != nullptr && _engine->process(data);
            }

            /// Returns false if the request is not pending or the client is detached.
            bool handle_response(const RequestId id, const std::span<const Data> data) {
                return _engine != nullptr && _engine->response(id, data);
            }

        private:
            friend class DataEngine;

            std::string _id;
            std::optional<std::string> _venue;
            DataEngine* _engine{};
        };

        explicit DataEngine(Bus& bus, const DataEngineConfig config = {}) noexcept:
            _bus(bus),
            _config(config) {}

        DataEngine(const DataEngine&) = delete;
        DataEngine& operator=(const DataEngine&) = delete;

        ~DataEngine() {
            for (auto& [id, entry]: _clients) {
                entry.client->_engine = nullptr;
            }
        }

        /// Bus topic the data of `type` with `key` is published on.
        [[nodiscard]]
        static std::string topic(const DataType type, const std::string_view key) {
            std::string result;
            result.reserve(6 + type.name().size() + key.size());
            result.append("data.").append(type.name()).append(".").append(key);
            return result;
        }

        template<typename T> requires is_data_type<T>
        [[nodiscard]]
        static std::string topic(const std::string_view key) {
            return topic(DataType::template of<T>(), key);
        }

        // ---- Lifecycle ----------------------------------------------------------------------

        [[nodiscard]]
        ComponentState state() const noexcept {
            return _state;
        }

        [[nodiscard]]
        bool is_running() const noexcept {
            return _state == ComponentState::Running;
        }

        /// Starts every registered client. Allowed from Ready and Stopped.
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

        /// Stops every registered client. Allowed from Running.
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

        /**
         * Resets every client and forgets subscriptions, pending requests, the cache and the
         * counters; clients and routing stay. Not allowed while running or while data is being
         * published. Request ids keep increasing, so a late response to a forgotten request is rejected.
         */
        std::expected<void, DataEngineError> reset() {
            if (_state == ComponentState::Running || _publish_depth != 0) {
                return std::unexpected(DataEngineError::InvalidState);
            }

            for (auto& [id, entry]: _clients) {
                entry.subscriptions.clear();
            }
            _pending.clear();
            std::apply([](auto&... cache) { (cache.clear(), ...); }, _cache);
            _command_count = _data_count = _request_count = _response_count = _dropped_count = 0;
            _state = ComponentState::Ready;
            for (auto* client: clients_snapshot()) {
                client->reset();
            }
            return {};
        }

        // ---- Clients ------------------------------------------------------------------------

        /// Takes ownership of `client`, routes its venue (if any) to it, and starts it if the engine runs.
        [[nodiscard]]
        std::expected<void, DataEngineError> register_client(std::unique_ptr<Client> client) {
            if (!client) {
                return std::unexpected(DataEngineError::NoClient);
            }

            const auto [it, inserted] = _clients.try_emplace(std::string(client->id()));
            if (!inserted) {
                return std::unexpected(DataEngineError::DuplicateClient);
            }

            Client& registered = *client;
            registered._engine = this;
            it->second.client = std::move(client);
            if (registered.venue()) {
                _venue_routing.insert_or_assign(*registered.venue(), std::string(registered.id()));
            }
            if (is_running()) {
                registered.start();
            }
            return {};
        }

        /**
         * Detaches the client and hands it back (null if unknown) without stopping it. Its routes,
         * subscriptions and pending requests are dropped; the handlers of those requests never run.
         */
        std::unique_ptr<Client> deregister_client(const std::string_view client_id) {
            const auto it = _clients.find(client_id);
            if (it == _clients.end()) {
                return nullptr;
            }

            const std::string id = it->first; // `client_id` may view the key erased below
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

        /// Routes commands and requests for `venue` to the client; replaces any earlier route.
        [[nodiscard]]
        std::expected<void, DataEngineError> register_venue_routing(const std::string_view client_id, std::string venue) {
            const auto it = _clients.find(client_id);
            if (it == _clients.end()) {
                return std::unexpected(DataEngineError::NoClient);
            }

            _venue_routing.insert_or_assign(std::move(venue), it->first);
            return {};
        }

        /// Routes whatever names neither a client nor a routed venue to this client.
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

            return std::string_view(*_default_client);
        }

        /// Registered client ids, sorted.
        [[nodiscard]]
        std::vector<std::string> registered_clients() const {
            std::vector<std::string> result;
            result.reserve(_clients.size());
            for (const auto& [id, entry]: _clients) {
                result.push_back(id);
            }
            std::ranges::sort(result);
            return result;
        }

        // ---- Commands -----------------------------------------------------------------------

        std::expected<void, DataEngineError> execute(const Command& command) {
            ++_command_count;
            return std::visit([this](const auto& cmd) { return this->handle(cmd); }, command);
        }

        /// Total Subscribe count for (type, key) that is not yet matched by an Unsubscribe, over all clients.
        [[nodiscard]]
        std::size_t subscription_count(const DataType type, const std::string_view key) const {
            const std::string name = topic(type, key);
            std::size_t total = 0;
            for (const auto& [id, entry]: _clients) {
                if (const auto it = entry.subscriptions.find(name); it != entry.subscriptions.end()) {
                    total += it->second.count;
                }
            }
            return total;
        }

        /// Active subscriptions, sorted by client id, then type, then key.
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

        /**
         * Caches `data` and publishes it on its topic. Returns false if the sequence check dropped it.
         * Data is accepted whether or not anything subscribed to it, and in any lifecycle state.
         */
        bool process(const Data& data) {
            ++_data_count;
            return std::visit([&](const auto& item) { return process_item(item, data); }, data);
        }

        template<typename T> requires is_data_type<T>
        bool process(const T& item) {
            return process(Data(std::in_place_type<T>, item));
        }

        // ---- Requests -----------------------------------------------------------------------

        /// Forwards the request to its client; `handler` runs once when the client answers.
        std::expected<RequestId, DataEngineError> request(const DataRequest& request, ResponseHandler handler) {
            ++_request_count;
            const auto entry = route(request.client_id, request.venue);
            if (entry == nullptr) {
                return std::unexpected(DataEngineError::NoClient);
            }

            const RequestId id = _next_request_id++;
            Client& client = *entry->client;
            _pending.try_emplace(id, std::move(handler), std::string(client.id()));
            client.request(id, request); // may answer before returning
            return id;
        }

        /// Hands `data` to the handler of request `id`. Returns false if `id` is not pending.
        bool response(const RequestId id, const std::span<const Data> data) {
            ++_response_count;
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

        /// Most recent accepted item of type T for `key`, or null.
        template<typename T> requires is_data_type<T>
        [[nodiscard]]
        const T* last(const std::string_view key) const {
            const auto& cache = std::get<Cache<T>>(_cache);
            const auto it = cache.find(key);
            if (it == cache.end() || it->second.history.empty()) {
                return nullptr;
            }

            return &it->second.history.back();
        }

        /// Up to cache_capacity recent items of type T for `key`, oldest first.
        template<typename T> requires is_data_type<T>
        [[nodiscard]]
        const std::deque<T>& history(const std::string_view key) const {
            static const std::deque<T> empty;
            const auto& cache = std::get<Cache<T>>(_cache);
            const auto it = cache.find(key);
            return it == cache.end() ? empty : it->second.history;
        }

        // ---- Counters -----------------------------------------------------------------------

        [[nodiscard]]
        std::size_t command_count() const noexcept {
            return _command_count;
        }

        [[nodiscard]]
        std::size_t data_count() const noexcept {
            return _data_count;
        }

        [[nodiscard]]
        std::size_t request_count() const noexcept {
            return _request_count;
        }

        [[nodiscard]]
        std::size_t response_count() const noexcept {
            return _response_count;
        }

        /// Data rejected by the sequence check.
        [[nodiscard]]
        std::size_t dropped_count() const noexcept {
            return _dropped_count;
        }

    private:
        struct Subscription {
            explicit Subscription(const DataType type, std::string key) noexcept:
                type(type),
                key(std::move(key)) {}

            DataType type;
            std::string key;
            std::size_t count{};
        };

        struct ClientEntry {
            std::unique_ptr<Client> client;
            StringMap<Subscription> subscriptions; // by topic
        };

        struct PendingRequest {
            explicit PendingRequest(ResponseHandler handler, std::string client_id) noexcept:
                handler(std::move(handler)),
                client_id(std::move(client_id)) {}

            ResponseHandler handler;
            std::string client_id;
        };

        template<typename T>
        struct CacheEntry {
            explicit CacheEntry(std::string topic) noexcept:
                topic(std::move(topic)) {}

            std::string topic; // node-stable, so it can be published by view
            std::deque<T> history;
            std::optional<std::chrono::milliseconds> last_ts;
        };

        template<typename T>
        using Cache = StringMap<CacheEntry<T>>; // by key

        /// Counts nested publishes so reset() cannot free a topic a publish still views.
        class PublishGuard {
        public:
            explicit PublishGuard(DataEngine& engine) noexcept: _engine(engine) {
                ++_engine._publish_depth;
            }

            ~PublishGuard() {
                --_engine._publish_depth;
            }

            PublishGuard(const PublishGuard&) = delete;
            PublishGuard& operator=(const PublishGuard&) = delete;

        private:
            DataEngine& _engine;
        };

        std::expected<void, DataEngineError> handle(const Subscribe& cmd) {
            const auto entry = route(cmd.client_id, cmd.venue);
            if (entry == nullptr) {
                return std::unexpected(DataEngineError::NoClient);
            }

            auto& sub = entry->subscriptions.try_emplace(topic(cmd.type, cmd.key), cmd.type, cmd.key).first->second;
            if (++sub.count == 1) {
                entry->client->subscribe(cmd.type, cmd.key);
            }
            return {};
        }

        std::expected<void, DataEngineError> handle(const Unsubscribe& cmd) {
            const auto entry = route(cmd.client_id, cmd.venue);
            if (entry == nullptr) {
                return std::unexpected(DataEngineError::NoClient);
            }

            const auto it = entry->subscriptions.find(topic(cmd.type, cmd.key));
            if (it == entry->subscriptions.end()) {
                return std::unexpected(DataEngineError::NotSubscribed);
            }

            if (--it->second.count == 0) {
                entry->subscriptions.erase(it);
                entry->client->unsubscribe(cmd.type, cmd.key);
            }
            return {};
        }

        template<typename T>
        bool process_item(const T& item, const Data& data) {
            auto& cache = std::get<Cache<T>>(_cache);
            const auto& key_holder = DataTraits<T>::key(item); // may be a temporary std::string
            const std::string_view key = key_holder;

            auto it = cache.find(key);
            if (it == cache.end()) {
                it = cache.try_emplace(std::string(key), topic(DataType::template of<T>(), key)).first;
            }

            CacheEntry<T>& entry = it->second;
            const std::chrono::milliseconds ts = item.ts_event();
            if (_config.validate_data_sequence && entry.last_ts && ts < *entry.last_ts) {
                ++_dropped_count;
                return false;
            }

            entry.last_ts = ts;
            if (_config.cache_capacity != 0) {
                if (entry.history.size() == _config.cache_capacity) {
                    entry.history.pop_front();
                }
                entry.history.push_back(item);
            }

            const PublishGuard guard(*this);
            _bus.publish(entry.topic, data);
            return true;
        }

        [[nodiscard]]
        ClientEntry* find_client(const std::string_view client_id) noexcept {
            const auto it = _clients.find(client_id);
            return it == _clients.end() ? nullptr : &it->second;
        }

        [[nodiscard]]
        ClientEntry* route(const std::optional<std::string>& client_id, const std::optional<std::string>& venue) noexcept {
            if (client_id) {
                return find_client(*client_id);
            }
            if (venue) {
                if (const auto it = _venue_routing.find(*venue); it != _venue_routing.end()) {
                    return find_client(it->second);
                }
            }
            return _default_client ? find_client(*_default_client) : nullptr;
        }

        /// Lifecycle hooks may register clients (rehashing the map), so they run over a copy.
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
        DataEngineConfig _config;
        ComponentState _state{ComponentState::Ready};

        StringMap<ClientEntry> _clients;
        StringMap<std::string> _venue_routing; // venue -> client id
        std::optional<std::string> _default_client;

        std::unordered_map<RequestId, PendingRequest> _pending;
        RequestId _next_request_id{1};

        std::tuple<Cache<Ts>...> _cache;
        std::size_t _publish_depth{};

        std::size_t _command_count{};
        std::size_t _data_count{};
        std::size_t _request_count{};
        std::size_t _response_count{};
        std::size_t _dropped_count{};
    };
}
