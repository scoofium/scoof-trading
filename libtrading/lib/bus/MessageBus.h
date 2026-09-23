#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <iterator>
#include <list>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "Subscription.h"
#include "tools/StringMap.h"

namespace scoof {
    template<typename Message>
    class MessageBus final {
    public:
        using MessageHandler = std::function<void(const Message&)>;
        /// Handles a request; answer it (now or later) with MessageBus::response(id, ...).
        using RequestHandler = std::function<void(std::uint64_t id, const Message&)>;
        /// Handle to a subscription. Valid from subscribe() until the first unsubscribe() of it;
        /// after that it must be discarded (it refers to an erased list node).
        using SubscriptionId = std::list<Subscription<Message>>::iterator;

        /// Registers `handler` at `endpoint`. Returns false if the endpoint is already taken.
        bool register_endpoint(std::string endpoint, MessageHandler handler) {
            return _endpoints.try_emplace(std::move(endpoint), std::move(handler)).second;
        }

        /// Registers a request handler at `endpoint`. Returns false if the name is taken by a service.
        bool register_service(std::string endpoint, RequestHandler handler) {
            return _services.try_emplace(std::move(endpoint), std::move(handler)).second;
        }

        /// Returns false if nothing was registered at `endpoint`.
        bool deregister_endpoint(const std::string_view endpoint) {
            return remove_key(_endpoints, _retired_endpoints, endpoint) || remove_key(_services, _retired_services, endpoint);
        }

        [[nodiscard]]
        bool is_registered(const std::string_view endpoint) const {
            return _endpoints.contains(endpoint) || _services.contains(endpoint);
        }

        [[nodiscard]]
        std::vector<std::string> endpoints() const {
            std::vector<std::string> result;
            for (const auto& [name, _]: _endpoints) {
                result.push_back(name);
            }
            for (const auto& [name, _]: _services) {
                result.push_back(name);
            }
            std::ranges::sort(result);
            return result;
        }

        /// Delivers `message` to `endpoint`. Returns false if no such endpoint exists.
        bool send(const std::string_view endpoint, const Message& message) {
            const auto it = _endpoints.find(endpoint);
            if (it == _endpoints.end()) {
                return false;
            }

            ++_sent_count;
            const DispatchGuard guard(*this); // keeps the handler alive if it deregisters itself
            it->second(message);
            return true;
        }

        /**
         * Subscribes `handler` to topics matching `pattern`.
         * Subscribers with a greater `priority` run first; ties run in subscription order.
         */
        SubscriptionId subscribe(std::string pattern, MessageHandler handler, int priority = 0) {
            _subscriptions.emplace_back(std::move(pattern), std::move(handler), priority);
            ++_active_subscriptions;
            invalidate_cache();
            return std::prev(_subscriptions.end());
        }

        /// O(1). Returns false if `id` was already unsubscribed while a dispatch was still in flight;
        /// a handle must not be reused once the dispatch has ended.
        bool unsubscribe(const SubscriptionId id) {
            if (!id->active) {
                return false;
            }

            id->active = false;
            --_active_subscriptions;
            if (_dispatch_depth == 0) {
                _subscriptions.erase(id);
            } else {
                _retired_subscriptions.push_back(id); // an in-flight publish may still point at it
            }
            invalidate_cache();
            return true;
        }

        /// True if any subscription matches the concrete `topic`.
        [[nodiscard]]
        bool has_subscribers(const std::string_view topic) {
            return !matching(topic).empty();
        }

        [[nodiscard]]
        std::size_t subscription_count() const noexcept {
            return _active_subscriptions;
        }

        /// Distinct subscription patterns, sorted.
        [[nodiscard]]
        std::vector<std::string> patterns() const {
            std::vector<std::string> result;
            for (const auto& s: _subscriptions) {
                if (s.active) {
                    result.push_back(s.pattern);
                }
            }
            std::ranges::sort(result);
            result.erase(std::ranges::unique(result).begin(), result.end());
            return result;
        }

        /// Delivers `message` to every subscriber matching `topic`. Returns the number of deliveries.
        std::size_t publish(const std::string_view topic, const Message& message) {
            ++_pub_count;
            // Iterated in place: a handler that changes subscriptions retires this cache entry
            // instead of destroying it (see invalidate_cache), and nodes are only erased afterwards.
            const Matches& subs = matching(topic);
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

        /**
         * Sends `payload` to the service at `endpoint` and remembers `callback` under a fresh
         * correlation id, which is returned. Returns 0 (never a valid id) if there is no such service.
         */
        CorrelationId request(const std::string_view endpoint, const Message& payload, MessageHandler callback) {
            const auto it = _services.find(endpoint);
            if (it == _services.end()) {
                return 0;
            }

            const auto id = ++_next_correlation_id;
            _correlation.emplace(id, std::move(callback));
            ++_req_count;
            const DispatchGuard guard(*this);
            it->second(id, payload);
            return id;
        }

        /// Completes request `id`. Returns false if unknown or already answered.
        bool response(CorrelationId id, const Message& message) {
            const auto it = _correlation.find(id);
            if (it == _correlation.end()) {
                return false;
            }

            const auto callback = std::move(it->second);
            _correlation.erase(it);
            ++_res_count;
            callback(message);
            return true;
        }

        [[nodiscard]]
        std::size_t pending_requests() const noexcept {
            return _correlation.size();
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
        using Matches = std::vector<Subscription<Message>*>;
        using TopicCache = StringMap<Matches>;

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
            for (const auto id: _retired_subscriptions) {
                _subscriptions.erase(id);
            }
            _retired_subscriptions.clear();
        }

        template<typename Map, typename Nodes>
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

        /// Active subscriptions matching `topic`, best priority first. The reference stays valid
        /// until the outermost publish returns, even if the cache is invalidated meanwhile.
        const Matches& matching(const std::string_view topic) {
            if (const auto it = _topic_cache.find(topic); it != _topic_cache.end()) {
                return it->second;
            }

            Matches result;
            for (auto& s: _subscriptions) {
                if (s.active && matches(s.pattern, topic)) {
                    result.push_back(&s);
                }
            }
            // Stable: equal priorities keep subscription order.
            std::ranges::stable_sort(result, [](const auto* a, const auto* b) { return a->priority > b->priority; });
            return _topic_cache.emplace(std::string(topic), std::move(result)).first->second;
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

        StringMap<MessageHandler> _endpoints;
        StringMap<RequestHandler> _services;
        std::list<Subscription<Message>> _subscriptions;
        TopicCache _topic_cache;
        std::vector<TopicCache> _retired_caches;
        std::vector<SubscriptionId> _retired_subscriptions;
        std::vector<typename StringMap<MessageHandler>::node_type> _retired_endpoints;
        std::vector<typename StringMap<RequestHandler>::node_type> _retired_services;
        std::unordered_map<CorrelationId, MessageHandler> _correlation;

        std::size_t _active_subscriptions{0};
        std::size_t _dispatch_depth{0};
        CorrelationId _next_correlation_id{0};
        std::size_t _sent_count{0};
        std::size_t _req_count{0};
        std::size_t _res_count{0};
        std::size_t _pub_count{0};
    };
}
