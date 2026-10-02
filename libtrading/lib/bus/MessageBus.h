#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

#include "bus/Handles.h"
#include "hive/Hive.h"
#include "hive/MultiHive.h"
#include "StringMap.h"
#include "str/CString.h"
#include "TypePack.h"

namespace scoof {
    /**
     * Point-to-point, pub/sub and request/response messaging; every message is one of Ts.
     *
     * Every handler takes one concrete message type T, named as the template argument of the call
     * that registers it (it defaults to the only type of a single-type bus), and only ever sees
     * messages of that type. Messages may be passed as a concrete T or as a Message variant.
     *
     * Names and topics may be given as strings, or as Topic and Endpoint handles that resolve once
     * and are then used without a lookup: the fast path for anything sent repeatedly.
     *
     * Single-threaded. Subscriptions, Responders and handles refer to the bus, so it is neither
     * copied nor moved, and Subscriptions and Responders must not outlive it.
     */
    template<typename... Ts>
    class MessageBus final {
        static_assert(sizeof...(Ts) > 0, "MessageBus needs at least one message type");
        static_assert(distinct_types<Ts...>(), "MessageBus message types must be distinct");

        /// Endpoint and service names, subscription patterns and cached topics: immutable, inline up
        /// to 14 characters, and a copy never allocates.
        using Name = CString<>;

        /// Keyed by Name and probed by any std::string_view, without building a key.
        template<typename V>
        using NameMap = std::unordered_map<Name, V, StringHash, std::equal_to<>>;

        /// The part of `pattern` before its first wildcard: every topic it matches starts with it.
        static constexpr std::string_view literal_prefix(const std::string_view pattern) noexcept {
            // A plain loop: find_first_of with a character set looks each character up in the set.
            const auto wildcard = std::ranges::find_if(pattern, [](const char c) { return c == '*' || c == '?'; });
            return pattern.substr(0, static_cast<std::size_t>(wildcard - pattern.begin()));
        }

        /// Default message type of the registering calls: the only type, if there is just one.
        using Sole = sole_t<Ts...>;

        /// Topics cached at once. Past this, the cache starts over, so publishing to ever new topics
        /// does not grow it without bound; Topic handles then re-resolve.
        static constexpr std::size_t TOPIC_CACHE_LIMIT = 4096;

        /// Up to this many cached topics, a subscription change tries each one instead of the index.
        static constexpr std::size_t SMALL_TOPIC_CACHE = 8;

    public:
        using Message = std::variant<Ts...>;

        /// Move-only callables are accepted, e.g. ones that own a std::unique_ptr.
        template<typename T>
        using MessageHandler = std::move_only_function<void(const T&)>;

        template<typename R>
        class Responder;

        /// Serves a request of type T, answering with an R through the Responder, now or later.
        template<typename T, typename R>
        using ServiceHandler = std::move_only_function<void(const T&, Responder<R>)>;

        struct Stats final {
            std::size_t subscriptions{};    // active subscriptions
            std::size_t published{};        // publish calls
            std::size_t sent{};             // messages delivered to an endpoint
            std::size_t requests{};         // requests a service accepted
            std::size_t responses{};        // requests answered
            std::size_t unanswered{};       // requests whose Responder was dropped without an answer
            std::size_t pending_requests{}; // requests awaiting an answer
        };

    private:
        template<typename T>
        struct Record final {
            Record(Name pattern, MessageHandler<T> handler, const int priority, const std::size_t sequence) noexcept:
                pattern(std::move(pattern)),
                prefix_size(literal_prefix(this->pattern.view()).size()),
                handler(std::move(handler)),
                priority(priority),
                sequence(sequence) {}

            Name pattern;
            std::size_t prefix_size; // of literal_prefix(pattern), found once
            MessageHandler<T> handler;
            int priority;
            std::size_t sequence; // subscription order: Hive slots are reused, so their order is not it
            bool active{true};
        };

        /// One Hive per message type: a scan over the subscriptions is a tight loop per type.
        using Records = MultiHive<Record<Ts>...>;
        using RecordPtr = std::variant<Record<Ts>*...>;

        /// Active subscribers per message type, best priority first, then in subscription order.
        template<typename T>
        using Subscribers = std::vector<Record<T>*>;
        using Matches = std::tuple<Subscribers<Ts>...>;
        using TopicCache = NameMap<Matches>;

        using AnyMessageHandler = std::variant<MessageHandler<Ts>...>;

        /// A request awaiting its answer: the requester's callback, of the service's response type.
        struct Correlation final {
            AnyMessageHandler callback;
        };

        /// A service, its handler erased to the indices of its request and response types.
        struct Service final {
            std::size_t request_type;
            std::size_t response_type;
            std::move_only_function<void(const void* request, Correlation& correlation)> serve;
        };

    public:
        /**
         * Keeps a subscription active for as long as it lives; destroying it unsubscribes, and
         * release() keeps the subscription for the life of the bus instead. Move-only.
         */
        class Subscription final {
        public:
            Subscription() noexcept = default;

            Subscription(Subscription&& other) noexcept:
                _bus(std::exchange(other._bus, nullptr)),
                _record(other._record) {}

            Subscription& operator=(Subscription&& other) noexcept {
                if (this != &other) {
                    unsubscribe();
                    _bus = std::exchange(other._bus, nullptr);
                    _record = other._record;
                }
                return *this;
            }

            ~Subscription() {
                unsubscribe();
            }

            /// Ends the subscription now; a no-op once it has ended or been released. May be called
            /// from a handler, its own included: a publish in flight skips it from then on.
            void unsubscribe() noexcept {
                if (_bus != nullptr) {
                    std::exchange(_bus, nullptr)->remove(_record);
                }
            }

            /// Lets go of the subscription without ending it: it stays for the life of the bus.
            void release() noexcept {
                _bus = nullptr;
            }

            /// True while this guard owns an active subscription.
            [[nodiscard]]
            explicit operator bool() const noexcept {
                return _bus != nullptr;
            }

        private:
            friend MessageBus;

            Subscription(MessageBus* bus, const RecordPtr record) noexcept:
                _bus(bus),
                _record(record) {}

            MessageBus* _bus{};
            RecordPtr _record{};
        };

        /**
         * Answers one request with an R, at most once: answering again returns false. May be kept
         * and answered later. Dropping it unanswered ends the request; the requester's callback is
         * then never called, and Stats::unanswered counts it. Move-only.
         */
        template<typename R>
        class Responder final {
        public:
            Responder(Responder&& other) noexcept:
                _bus(std::exchange(other._bus, nullptr)),
                _correlation(std::exchange(other._correlation, nullptr)) {}

            Responder& operator=(Responder&& other) noexcept {
                if (this != &other) {
                    drop();
                    _bus = std::exchange(other._bus, nullptr);
                    _correlation = std::exchange(other._correlation, nullptr);
                }
                return *this;
            }

            ~Responder() {
                drop();
            }

            /// Delivers `response` to the requester's callback. Returns false if already answered.
            bool operator()(const R& response) {
                if (_correlation == nullptr) {
                    return false;
                }

                auto* const correlation = std::exchange(_correlation, nullptr);
                std::exchange(_bus, nullptr)->template answer<R>(*correlation, response);
                return true;
            }

            /// True while the request still awaits this Responder's answer.
            [[nodiscard]]
            explicit operator bool() const noexcept {
                return _correlation != nullptr;
            }

        private:
            friend MessageBus;

            Responder(MessageBus* bus, Correlation* correlation) noexcept:
                _bus(bus),
                _correlation(correlation) {}

            void drop() noexcept {
                if (_correlation != nullptr) {
                    std::exchange(_bus, nullptr)->abandon(*std::exchange(_correlation, nullptr));
                }
            }

            MessageBus* _bus{};
            Correlation* _correlation{};
        };

        MessageBus():
            _generation(details::next_bus_generation()),
            _endpoint_generation(details::next_bus_generation()) {}

        MessageBus(const MessageBus&) = delete;
        MessageBus& operator=(const MessageBus&) = delete;

        // ---- Point-to-point ---------------------------------------------------------------------

        /// Registers `handler` for messages of type T at `endpoint`. Returns false if the endpoint is
        /// already taken, or `handler` is empty.
        template<typename T = Sole> requires one_of<T, Ts...>
        [[nodiscard]]
        bool register_endpoint(const std::string_view endpoint, MessageHandler<std::type_identity_t<T>> handler) {
            if (!handler) {
                return false;
            }

            const bool added = _endpoints.try_emplace(Name(endpoint), std::in_place_type<MessageHandler<T>>, std::move(handler)).second;
            if (added) {
                _endpoint_generation = details::next_bus_generation(); // an Endpoint that found nothing may now
            }
            return added;
        }

        /// Returns false if nothing was registered at `endpoint`.
        [[nodiscard]]
        bool deregister_endpoint(const std::string_view endpoint) {
            const bool removed = remove_key(_endpoints, _retired_endpoints, endpoint);
            if (removed) {
                _endpoint_generation = details::next_bus_generation();
            }
            return removed;
        }

        [[nodiscard]]
        bool is_registered(const std::string_view endpoint) const {
            return _endpoints.contains(endpoint) || _services.contains(endpoint);
        }

        /// Delivers `message` to `endpoint`. Returns false if there is no such endpoint or it takes another type.
        template<typename T> requires one_of<T, Ts...>
        bool send(const std::string_view endpoint, const T& message) {
            const auto it = _endpoints.find(endpoint);
            if (it == _endpoints.end()) {
                return false;
            }

            auto* const handler = std::get_if<MessageHandler<T>>(&it->second);
            if (handler == nullptr) {
                return false;
            }

            deliver(*handler, message);
            return true;
        }

        bool send(const std::string_view endpoint, const Message& message) {
            return std::visit([&](const auto& item) { return send(endpoint, item); }, message);
        }

        /// As send() by name, without the lookup once `endpoint` has been resolved.
        template<typename T> requires one_of<T, Ts...>
        bool send(const Endpoint<T>& endpoint, const std::type_identity_t<T>& message) {
            auto* const handler = resolve(endpoint);
            if (handler == nullptr) {
                return false;
            }

            deliver(*handler, message);
            return true;
        }

        // ---- Publish/subscribe ------------------------------------------------------------------

        /**
         * Subscribes `handler` to messages of type T on topics matching `pattern` (see matches()),
         * for as long as the returned Subscription lives. Subscribers with a greater `priority` run
         * first; ties run in subscription order. An empty `handler` subscribes nothing, and the
         * returned Subscription is empty.
         */
        template<typename T = Sole> requires one_of<T, Ts...>
        [[nodiscard("the subscription ends when the returned Subscription is destroyed; release() keeps it")]]
        Subscription subscribe(const std::string_view pattern, MessageHandler<std::type_identity_t<T>> handler, const int priority = 0) {
            if (!handler) {
                return {};
            }

            auto it = _records.template emplace<Record<T>>(Name(pattern), std::move(handler), priority, _next_sequence++);
            ++_active_subscriptions;
            // Owned from here, so that if adding it to the cache throws, the guard removes it again.
            Subscription subscription(this, RecordPtr(std::in_place_type<Record<T>*>, &*it));
            add_to_cache(*it);
            return subscription;
        }

        /// Delivers `message` to every subscriber of type T matching `topic`. Returns the number of deliveries.
        template<typename T> requires one_of<T, Ts...>
        std::size_t publish(const std::string_view topic, const T& message) {
            // Iterated in place: a handler that changes subscriptions retires this cache entry
            // instead of changing it (see invalidate_cache), and records are only erased afterwards.
            return dispatch(std::get<Subscribers<T>>(matching(topic)), message);
        }

        std::size_t publish(const std::string_view topic, const Message& message) {
            return std::visit([&](const auto& item) { return publish(topic, item); }, message);
        }

        /// As publish() by name, without hashing or a lookup once `topic` has been resolved.
        template<typename T> requires one_of<T, Ts...>
        std::size_t publish(const Topic<T>& topic, const std::type_identity_t<T>& message) {
            return dispatch(std::get<Subscribers<T>>(resolve(topic)), message);
        }

        /// True if any subscription, of any message type, matches the concrete `topic`. Not const:
        /// the answer is cached like a publish's.
        [[nodiscard]]
        bool has_subscribers(const std::string_view topic) {
            return std::apply([](const auto&... subs) { return (!subs.empty() || ...); }, matching(topic));
        }

        /// True if a subscription of type T matches `topic`.
        template<typename T> requires one_of<T, Ts...>
        [[nodiscard]]
        bool has_subscribers(const Topic<T>& topic) {
            return !std::get<Subscribers<T>>(resolve(topic)).empty();
        }

        /// Distinct subscription patterns, sorted.
        [[nodiscard]]
        std::vector<std::string> patterns() const {
            std::vector<std::string> result;
            _records.for_each([&](const auto& record) {
                if (record.active) {
                    result.emplace_back(record.pattern.view());
                }
            });
            std::ranges::sort(result);
            result.erase(std::ranges::unique(result).begin(), result.end());
            return result;
        }

        // ---- Request/response -------------------------------------------------------------------

        /// Registers `handler` for requests of type T answered with an R. Returns false if the name
        /// is taken by another service, or `handler` is empty.
        template<typename T = Sole, typename R = T> requires one_of<T, Ts...> && one_of<R, Ts...>
        [[nodiscard]]
        bool register_service(const std::string_view service, ServiceHandler<std::type_identity_t<T>, std::type_identity_t<R>> handler) {
            if (!handler) {
                return false;
            }

            auto serve = [this, handler = std::move(handler)](const void* request, Correlation& correlation) mutable {
                handler(*static_cast<const T*>(request), Responder<R>(this, &correlation));
            };
            return _services.try_emplace(Name(service), Service{index_of<T, Ts...>(), index_of<R, Ts...>(), std::move(serve)}).second;
        }

        [[nodiscard]]
        bool deregister_service(const std::string_view service) {
            return remove_key(_services, _retired_services, service);
        }

        /**
         * Sends `payload` to `service` and calls `callback` with its answer, now or later; an empty
         * `callback` ignores the answer. Returns false if there is no such service, or it takes
         * requests of another type than T or answers with another than R.
         */
        template<typename R = Sole, typename T> requires one_of<R, Ts...> && one_of<T, Ts...>
        [[nodiscard]]
        bool request(const std::string_view service, const T& payload, MessageHandler<std::type_identity_t<R>> callback) {
            const auto it = _services.find(service);
            if (it == _services.end()) {
                return false;
            }

            Service& target = it->second;
            if (target.request_type != index_of<T, Ts...>() || target.response_type != index_of<R, Ts...>()) {
                return false;
            }

            auto correlation = _correlations.emplace(Correlation{AnyMessageHandler(std::in_place_type<MessageHandler<R>>, std::move(callback))});
            ++_stats.requests;
            const DispatchGuard guard(*this); // keeps the service alive if it deregisters itself
            target.serve(&payload, *correlation);
            return true;
        }

        template<typename R = Sole> requires one_of<R, Ts...>
        [[nodiscard]]
        bool request(const std::string_view service, const Message& payload, MessageHandler<std::type_identity_t<R>> callback) {
            return std::visit([&](const auto& item) { return request<R>(service, item, std::move(callback)); }, payload);
        }

        // ---- Inspection -------------------------------------------------------------------------

        [[nodiscard]]
        Stats stats() const noexcept {
            Stats result = _stats;
            result.subscriptions = _active_subscriptions;
            result.pending_requests = _correlations.size();
            return result;
        }

        /// Glob match: '*' matches any run of characters (including none), '?' exactly one.
        [[nodiscard]]
        static constexpr bool matches(const std::string_view pattern, const std::string_view topic) noexcept {
            std::size_t p = 0, t = 0;
            std::size_t star = std::string_view::npos, mark = 0;
            while (t < topic.size()) {
                if (p < pattern.size() && (pattern[p] == '?' || pattern[p] == topic[t])) {
                    ++p;
                    ++t;
                } else if (p < pattern.size() && pattern[p] == '*') {
                    star = p++;
                    mark = t;
                } else if (star != std::string_view::npos) {
                    p = star + 1;
                    t = ++mark;
                } else {
                    return false;
                }
            }
            while (p < pattern.size() && pattern[p] == '*') {
                ++p;
            }
            return p == pattern.size();
        }

    private:
        /// Marks the span in which handlers run. Anything a handler removes is only retired while
        /// a dispatch is in flight and released when the outermost one ends, even by an exception.
        class DispatchGuard final {
        public:
            explicit DispatchGuard(MessageBus& bus) noexcept:
                _bus(bus) {
                ++_bus._dispatch_depth;
            }

            ~DispatchGuard() {
                if (--_bus._dispatch_depth == 0 && _bus._has_retired) {
                    _bus.release_retired();
                }
            }

            DispatchGuard(const DispatchGuard&) = delete;
            DispatchGuard& operator=(const DispatchGuard&) = delete;

        private:
            MessageBus& _bus;
        };

        /// The order subscribers run in: greater priority first, equal priorities in subscription order.
        static constexpr auto runs_before = [](const auto* a, const auto* b) noexcept {
            return a->priority != b->priority ? a->priority > b->priority : a->sequence < b->sequence;
        };

        /// Calls f(matches) for each cached topic `record`'s pattern matches. Only the topics that
        /// start with the pattern's literal prefix are tried, found through the sorted index; a few
        /// topics are cheaper to try one by one than to look up.
        template<typename T, typename F>
        void for_each_cached_match(const Record<T>& record, F&& f) {
            const std::string_view pattern = record.pattern.view();
            const std::string_view prefix = pattern.substr(0, record.prefix_size);
            if (_topic_cache.size() <= SMALL_TOPIC_CACHE) {
                for (auto& [topic, cached]: _topic_cache) {
                    if (topic.starts_with(prefix) && matches(pattern, topic)) {
                        f(cached);
                    }
                }
                return;
            }

            for (auto it = _topic_index.lower_bound(prefix); it != _topic_index.end() && it->first.starts_with(prefix); ++it) {
                if (matches(pattern, it->first)) {
                    f(*it->second);
                }
            }
        }

        template<typename T>
        std::size_t dispatch(Subscribers<T>& subscribers, const T& message) {
            ++_stats.published;
            const DispatchGuard guard(*this);
            std::size_t delivered = 0;
            for (auto* const record: subscribers) {
                if (record->active) {
                    record->handler(message);
                    ++delivered;
                }
            }
            return delivered;
        }

        template<typename T>
        void deliver(MessageHandler<T>& handler, const T& message) {
            ++_stats.sent;
            const DispatchGuard guard(*this); // keeps the handler alive if it deregisters itself
            handler(message);
        }

        // Each handle is checked inline and resolved again out of line, so that the common case,
        // a handle that is still current, stays small enough to inline into publish() and send().

        /// The cache entry `topic` was resolved to, resolving it again when the cache has moved on.
        template<typename T>
        Matches& resolve(const Topic<T>& topic) {
            const auto& resolved = topic._resolved;
            if (resolved.bus == this && resolved.generation == _generation) {
                return *static_cast<Matches*>(resolved.target);
            }
            return reresolve(topic._resolved, topic.name());
        }

        Matches& reresolve(details::Resolution& resolved, const std::string_view topic) {
            resolved.target = &matching(topic); // may start the cache over, so before the generation
            resolved.bus = this;
            resolved.generation = _generation;
            return *static_cast<Matches*>(resolved.target);
        }

        /// The handler `endpoint` was resolved to, or null if there is none of type T.
        template<typename T>
        MessageHandler<T>* resolve(const Endpoint<T>& endpoint) {
            const auto& resolved = endpoint._resolved;
            if (resolved.bus == this && resolved.generation == _endpoint_generation) {
                return static_cast<MessageHandler<T>*>(resolved.target);
            }
            return reresolve<T>(endpoint._resolved, endpoint.name());
        }

        template<typename T>
        MessageHandler<T>* reresolve(details::Resolution& resolved, const std::string_view endpoint) {
            const auto it = _endpoints.find(endpoint);
            resolved.target = it == _endpoints.end() ? nullptr : std::get_if<MessageHandler<T>>(&it->second);
            resolved.bus = this;
            resolved.generation = _endpoint_generation;
            return static_cast<MessageHandler<T>*>(resolved.target);
        }

        /// Active subscriptions matching `topic` per message type, best priority first. The reference
        /// stays valid until the outermost publish returns, even if the cache is invalidated meanwhile.
        [[nodiscard]]
        Matches& matching(const std::string_view topic) {
            // Only the lookup here, so that publishing a cached topic stays small enough to inline.
            if (const auto it = _topic_cache.find(topic); it != _topic_cache.end()) {
                return it->second;
            }
            return cache_topic(topic);
        }

        /// Works out and caches the matches of a topic not in the cache.
        Matches& cache_topic(const std::string_view topic) {
            if (_topic_cache.size() >= TOPIC_CACHE_LIMIT) {
                invalidate_cache();
            }

            Matches result;
            _records.for_each([&]<typename T>(Record<T>& record) {
                if (record.active && matches(record.pattern, topic)) {
                    std::get<Subscribers<T>>(result).push_back(&record);
                }
            });
            std::apply([](auto&... subscribers) { (std::ranges::sort(subscribers, runs_before), ...); }, result);

            const auto cached = _topic_cache.emplace(Name(topic), std::move(result)).first;
            try {
                // Keyed by a view of the node's own name, which stays put as long as the node.
                _topic_index.emplace(cached->first.view(), &cached->second);
            } catch (...) {
                _topic_cache.erase(cached); // an entry missing from the index would go stale
                throw;
            }
            return cached->second;
        }

        /// Adds a new subscription to the cached topics it matches, keeping the cache.
        template<typename T>
        void add_to_cache(Record<T>& record) {
            if (_dispatch_depth != 0) {
                return invalidate_cache(); // a publish in flight may be iterating these lists
            }

            for_each_cached_match(record, [&](Matches& cached) {
                auto& subscribers = std::get<Subscribers<T>>(cached);
                subscribers.insert(std::ranges::upper_bound(subscribers, &record, runs_before), &record);
            });
        }

        /// Ends the subscription `record`, unless it has ended already.
        void remove(const RecordPtr pointer) noexcept {
            std::visit([&]<typename T>(Record<T>* const record) {
                if (!std::exchange(record->active, false)) {
                    return;
                }

                --_active_subscriptions;
                if (_dispatch_depth != 0) {
                    // A publish in flight may hold this record: retire it with the cache instead.
                    invalidate_cache();
                    _retired_records.push_back(pointer);
                    _has_retired = true;
                    return;
                }

                for_each_cached_match(*record, [&](Matches& cached) {
                    std::erase(std::get<Subscribers<T>>(cached), record);
                });
                erase(record);
            }, pointer);
        }

        template<typename T>
        void erase(Record<T>* const record) noexcept {
            _records.erase(_records.get_iterator(record));
        }

        /// Starts the topic cache over; Topic handles re-resolve.
        void invalidate_cache() {
            _generation = details::next_bus_generation();
            _topic_index.clear(); // only ever describes the current cache
            if (_dispatch_depth == 0) {
                _topic_cache.clear();
            } else if (!_topic_cache.empty()) {
                // Moving a node-based map keeps its element addresses, so in-flight publishes
                // holding a reference into it stay valid until the outermost one finishes.
                _retired_caches.push_back(std::move(_topic_cache));
                _topic_cache.clear(); // moved-from state is unspecified
                _has_retired = true;
            }
        }

        template<typename R>
        void answer(Correlation& correlation, const R& response) {
            // Taken out first: the callback may make requests of its own, which reuse the slot.
            auto callback = std::move(std::get<MessageHandler<R>>(correlation.callback));
            _correlations.erase(_correlations.get_iterator(&correlation));
            ++_stats.responses;
            if (callback) {
                callback(response);
            }
        }

        void abandon(Correlation& correlation) noexcept {
            _correlations.erase(_correlations.get_iterator(&correlation));
            ++_stats.unanswered;
        }

        template<typename Map, typename Nodes>
        [[nodiscard]]
        bool remove_key(Map& map, Nodes& retired, const std::string_view key) {
            const auto it = map.find(key);
            if (it == map.end()) {
                return false;
            }

            if (_dispatch_depth == 0) {
                map.erase(it);
            } else {
                // The running handler may be this very entry: keep its node (and address) alive.
                retired.push_back(map.extract(it));
                _has_retired = true;
            }
            return true;
        }

        void release_retired() {
            _retired_caches.clear();
            _retired_endpoints.clear();
            _retired_services.clear();
            for (const auto pointer: _retired_records) {
                std::visit([this](auto* const record) { erase(record); }, pointer);
            }
            _retired_records.clear();
            _has_retired = false;
        }

        NameMap<AnyMessageHandler> _endpoints;
        NameMap<Service> _services;
        Records _records;
        TopicCache _topic_cache;
        /// The current cache's topics in order, so the ones a pattern may match are found by its
        /// literal prefix instead of trying every topic. Views of the cache's own keys.
        std::map<std::string_view, Matches*, std::less<>> _topic_index;
        Hive<Correlation> _correlations;

        std::vector<TopicCache> _retired_caches;
        std::vector<RecordPtr> _retired_records;
        std::vector<typename NameMap<AnyMessageHandler>::node_type> _retired_endpoints;
        std::vector<typename NameMap<Service>::node_type> _retired_services;
        bool _has_retired{false};

        std::uint64_t _generation;          // of the topic cache, for Topic handles
        std::uint64_t _endpoint_generation; // of the endpoints, for Endpoint handles
        std::size_t _next_sequence{};
        std::size_t _active_subscriptions{};
        std::size_t _dispatch_depth{};
        Stats _stats{};
    };
}
