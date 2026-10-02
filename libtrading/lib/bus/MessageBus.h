#pragma once

#include <algorithm>
#include <cstddef>
#include <functional>
#include <iterator>
#include <list>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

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

        /// Default message type of the registering calls: the only type, if there is just one.
        using Sole = sole_t<Ts...>;

    public:
        using Message = std::variant<Ts...>;

        template<typename T>
        using MessageHandler = std::function<void(const T&)>;

    private:
        using AnyMessageHandler = std::variant<MessageHandler<Ts>...>;

        /// A request awaiting its response.
        struct Correlation final {
            explicit Correlation(AnyMessageHandler handler) noexcept:
                handler(std::move(handler)) {}

            AnyMessageHandler handler;
            bool pending{true};
        };

        template<typename T>
        class Subscription final {
        public:
            explicit Subscription(CString<> pattern, MessageHandler<T> handler, const int priority, const std::size_t sequence) noexcept:
                pattern(std::move(pattern)),
                handler(std::move(handler)),
                priority(priority),
                sequence(sequence) {}

            CString<> pattern;
            MessageHandler<T> handler;
            int priority;
            std::size_t sequence; // subscription order: Hive slots are reused, so their order is not it
            bool active{true};
        };

        /// One Hive per message type: a scan over the subscriptions is a tight loop per type.
        using Subscriptions = MultiHive<Subscription<Ts>...>;

    public:
        /// Handle to a subscription. Valid from subscribe() until the first unsubscribe() of it;
        /// after that it must be discarded (its slot may be reused by a later subscription).
        class SubscriptionId final {
        public:
            SubscriptionId() noexcept = default;

            friend bool operator==(const SubscriptionId&, const SubscriptionId&) = default;

        private:
            friend MessageBus;

            template<typename T>
            explicit SubscriptionId(Subscription<T>& subscription) noexcept:
                _subscription(std::in_place_type<Subscription<T>*>, &subscription) {}

            template<typename F>
            decltype(auto) visit(F&& f) const {
                return std::visit([&](auto* subscription) -> decltype(auto) { return std::forward<F>(f)(*subscription); }, _subscription);
            }

            std::variant<Subscription<Ts>*...> _subscription;
        };
        /// Handle to a pending request. Valid from request() until the first response() to it;
        /// after that it must be discarded (it refers to an erased list node).
        using CorrelationId = std::list<Correlation>::iterator;
        /// Handles a request of type T; answer it (now or later) with MessageBus::response(id, ...).
        template<typename T>
        using RequestHandler = std::function<void(CorrelationId id, const T&)>;

    private:
        using AnyRequestHandler = std::variant<RequestHandler<Ts>...>;

    public:
        /// Registers `handler` for messages of type T at `endpoint`. Returns false if the endpoint is already taken.
        template<typename T = Sole> requires one_of<T, Ts...>
        [[nodiscard]]
        bool register_endpoint(const std::string_view endpoint, MessageHandler<std::type_identity_t<T>> handler) {
            return _endpoints.try_emplace(Name(endpoint), std::in_place_type<MessageHandler<T>>, std::move(handler)).second;
        }

        /// Registers a handler for requests of type T at `endpoint`. Returns false if the name is taken by a service.
        template<typename T = Sole> requires one_of<T, Ts...>
        [[nodiscard]]
        bool register_service(const std::string_view endpoint, RequestHandler<std::type_identity_t<T>> handler) {
            return _services.try_emplace(Name(endpoint), std::in_place_type<RequestHandler<T>>, std::move(handler)).second;
        }

        /// Returns false if nothing was registered at `endpoint`.
        [[nodiscard]]
        bool deregister_endpoint(const std::string_view endpoint) {
            return remove_key(_endpoints, _retired_endpoints, endpoint);
        }

        [[nodiscard]]
        bool deregister_service(const std::string_view endpoint) {
            return remove_key(_services, _retired_services, endpoint);
        }

        [[nodiscard]]
        bool is_registered(const std::string_view endpoint) const {
            return _endpoints.contains(endpoint) || _services.contains(endpoint);
        }

        /// Delivers `message` to `endpoint`. Returns false if there is no such endpoint or it takes another type.
        template<typename T> requires one_of<T, Ts...>
        [[nodiscard]]
        bool send(const std::string_view endpoint, const T& message) {
            const auto it = _endpoints.find(endpoint);
            if (it == _endpoints.end()) {
                return false;
            }

            const auto* handler = std::get_if<MessageHandler<T>>(&it->second);
            if (handler == nullptr) {
                return false;
            }

            ++_sent_count;
            const DispatchGuard guard(*this); // keeps the handler alive if it deregisters itself
            (*handler)(message);
            return true;
        }

        [[nodiscard]]
        bool send(const std::string_view endpoint, const Message& message) {
            return std::visit([&](const auto& item) { return send(endpoint, item); }, message);
        }

        /**
         * Subscribes `handler` to messages of type T on topics matching `pattern`.
         * Subscribers with a greater `priority` run first; ties run in subscription order.
         */
        template<typename T = Sole> requires one_of<T, Ts...>
        [[nodiscard]]
        SubscriptionId subscribe(const std::string_view pattern, MessageHandler<std::type_identity_t<T>> handler, int priority = 0) {
            auto it = _subscriptions.template emplace<Subscription<T>>(Name(pattern), std::move(handler), priority, _next_sequence++);
            ++_active_subscriptions;
            invalidate_cache();
            return SubscriptionId(*it);
        }

        /// O(1). Returns false if `id` was already unsubscribed while a dispatch was still in flight;
        /// a handle must not be reused once the dispatch has ended.
        [[nodiscard]]
        bool unsubscribe(const SubscriptionId id) {
            if (!id.visit([](auto& s) { return std::exchange(s.active, false); })) {
                return false;
            }

            --_active_subscriptions;
            if (_dispatch_depth == 0) {
                erase(id);
            } else {
                _retired_subscriptions.push_back(id); // an in-flight publish may still point at it
            }
            invalidate_cache();
            return true;
        }

        /// True if any subscription, of any message type, matches the concrete `topic`.
        [[nodiscard]]
        bool has_subscribers(const std::string_view topic) {
            return std::apply([](const auto&... subs) { return (!subs.empty() || ...); }, matching(topic));
        }

        [[nodiscard]]
        std::size_t subscription_count() const noexcept {
            return _active_subscriptions;
        }

        /// Distinct subscription patterns, sorted.
        [[nodiscard]]
        std::vector<std::string> patterns() const {
            std::vector<std::string> result;
            _subscriptions.for_each([&](const auto& s) {
                if (s.active) {
                    result.emplace_back(s.pattern.view());
                }
            });
            std::ranges::sort(result);
            result.erase(std::ranges::unique(result).begin(), result.end());
            return result;
        }

        /// Delivers `message` to every subscriber of type T matching `topic`. Returns the number of deliveries.
        template<typename T> 
        requires one_of<T, Ts...>
        [[nodiscard]]
        std::size_t publish(const std::string_view topic, const T& message) {
            ++_pub_count;
            // Iterated in place: a handler that changes subscriptions retires this cache entry
            // instead of destroying it (see invalidate_cache), and nodes are only erased afterwards.
            const Subscribers<T>& subs = std::get<Subscribers<T>>(matching(topic));
            const DispatchGuard guard(*this);
            std::size_t delivered = 0;
            for (const auto* s: subs) {
                if (s->active) {
                    s->handler(message);
                    ++delivered;
                }
            }
            return delivered;
        }

        [[nodiscard]]
        std::size_t publish(const std::string_view topic, const Message& message) {
            return std::visit([&](const auto& item) { return publish(topic, item); }, message);
        }

        /**
         * Sends `payload` to the service at `endpoint` and remembers `callback` until it is answered
         * with a message of type R. Returns the correlation id, or nothing if there is no such
         * service or it takes requests of another type.
         */
        template<typename R = Sole, typename T> 
        requires one_of<R, Ts...> && one_of<T, Ts...>
        [[nodiscard]]
        std::optional<CorrelationId> request(const std::string_view endpoint, const T& payload, MessageHandler<std::type_identity_t<R>> callback) {
            const auto it = _services.find(endpoint);
            if (it == _services.end()) {
                return std::nullopt;
            }

            const auto* service = std::get_if<RequestHandler<T>>(&it->second);
            if (service == nullptr) {
                return std::nullopt;
            }

            _correlation.emplace_back(AnyMessageHandler(std::in_place_type<MessageHandler<R>>, std::move(callback)));
            ++_pending_requests;
            ++_req_count;
            const auto id = std::prev(_correlation.end());
            const DispatchGuard guard(*this);
            (*service)(id, payload);
            return id;
        }

        template<typename R = Sole> 
        requires one_of<R, Ts...>
        [[nodiscard]]
        std::optional<CorrelationId> request(const std::string_view endpoint, const Message& payload, MessageHandler<std::type_identity_t<R>> callback) {
            return std::visit([&](const auto& item) { return request<R>(endpoint, item, std::move(callback)); }, payload);
        }

        /// O(1). Returns false if `id` was already answered while a dispatch was still in flight, or if it
        /// awaits a response of another type (it then stays pending); a handle must not be reused once
        /// the dispatch has ended.
        template<typename T> 
        requires one_of<T, Ts...>
        [[nodiscard]]
        bool response(const CorrelationId id, const T& message) {
            if (!id->pending) {
                return false;
            }

            auto* handler = std::get_if<MessageHandler<T>>(&id->handler);
            if (handler == nullptr) {
                return false;
            }

            id->pending = false;
            --_pending_requests;
            const auto callback = std::move(*handler);
            if (_dispatch_depth == 0) {
                _correlation.erase(id);
            } else {
                _retired_correlations.push_back(id);
            }
            ++_res_count;
            callback(message);
            return true;
        }

        bool response(const CorrelationId id, const Message& message) {
            return std::visit([&](const auto& item) { return response(id, item); }, message);
        }

        [[nodiscard]]
        std::size_t pending_requests() const noexcept {
            return _pending_requests;
        }

        [[nodiscard]]
        std::size_t sent_count() const noexcept {
            return _sent_count;
        }

        [[nodiscard]]
        std::size_t req_count() const noexcept {
            return _req_count;
        }

        [[nodiscard]]
        std::size_t res_count() const noexcept {
            return _res_count;
        }

        [[nodiscard]]
        std::size_t pub_count() const noexcept {
            return _pub_count;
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
        template<typename T>
        using Subscribers = std::vector<Subscription<T>*>;
        using Matches = std::tuple<Subscribers<Ts>...>;
        using TopicCache = NameMap<Matches>;

        /// Marks the span in which handlers run. Anything a handler removes is only retired while
        /// a dispatch is in flight and released when the outermost one ends, even by an exception.
        class DispatchGuard {
        public:
            explicit DispatchGuard(MessageBus& bus) noexcept: _bus(bus) {
                ++_bus._dispatch_depth;
            }

            ~DispatchGuard() {
                if (--_bus._dispatch_depth == 0) {
                    _bus.release_retired();
                }
            }

            DispatchGuard(const DispatchGuard&) = delete;
            DispatchGuard& operator=(const DispatchGuard&) = delete;

        private:
            MessageBus& _bus;
        };

        void release_retired() {
            _retired_caches.clear();
            _retired_endpoints.clear();
            _retired_services.clear();
            for (const auto id: _retired_correlations) {
                _correlation.erase(id);
            }
            _retired_correlations.clear();
            for (const auto id: _retired_subscriptions) {
                erase(id);
            }
            _retired_subscriptions.clear();
        }

        void erase(const SubscriptionId id) {
            id.visit([this](auto& s) { _subscriptions.erase(_subscriptions.get_iterator(&s)); });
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
            }
            return true;
        }

        /// Active subscriptions matching `topic` per message type, best priority first. The reference
        /// stays valid until the outermost publish returns, even if the cache is invalidated meanwhile.
        [[nodiscard]]
        const Matches& matching(const std::string_view topic) {
            if (const auto it = _topic_cache.find(topic); it != _topic_cache.end()) {
                return it->second;
            }

            Matches result;
            _subscriptions.for_each([&]<typename T>(Subscription<T>& s) {
                if (s.active && matches(s.pattern, topic)) {
                    std::get<Subscribers<T>>(result).push_back(&s);
                }
            });
            std::apply([](auto&... subs) {
                // Equal priorities keep subscription order.
                (std::ranges::sort(subs, [](const auto* a, const auto* b) {
                    return a->priority != b->priority ? a->priority > b->priority : a->sequence < b->sequence;
                }), ...);
            }, result);
            return _topic_cache.emplace(Name(topic), std::move(result)).first->second;
        }

        void invalidate_cache() {
            if (_dispatch_depth == 0) {
                _topic_cache.clear();
            } else if (!_topic_cache.empty()) {
                // Moving a node-based map keeps its element addresses, so in-flight publishes
                // holding a reference into it stay valid until the outermost one finishes.
                _retired_caches.push_back(std::move(_topic_cache));
                _topic_cache.clear(); // moved-from state is unspecified
            }
        }

        NameMap<AnyMessageHandler> _endpoints;
        NameMap<AnyRequestHandler> _services;
        Subscriptions _subscriptions;
        TopicCache _topic_cache;
        std::vector<TopicCache> _retired_caches;
        std::vector<SubscriptionId> _retired_subscriptions;
        std::vector<typename NameMap<AnyMessageHandler>::node_type> _retired_endpoints;
        std::vector<typename NameMap<AnyRequestHandler>::node_type> _retired_services;
        std::list<Correlation> _correlation;
        std::vector<CorrelationId> _retired_correlations;

        std::size_t _next_sequence{};
        std::size_t _active_subscriptions{};
        std::size_t _dispatch_depth{};
        std::size_t _pending_requests{};
        std::size_t _sent_count{};
        std::size_t _req_count{};
        std::size_t _res_count{};
        std::size_t _pub_count{};
    };
}
