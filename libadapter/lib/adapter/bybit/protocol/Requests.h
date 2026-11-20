#pragma once

#include <chrono>
#include <concepts>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace scoof::bybit {
    // The text frames to send on Bybit's V5 WebSocket streams. `req_id`, if not empty, comes
    // back in the OpResponse that answers the request.

    template<typename R>
    concept TopicRange = std::ranges::input_range<R> && std::convertible_to<std::ranges::range_reference_t<R>, std::string_view>;

    namespace details {
        // {"req_id":...,"op":op,"args":[...]}, without "args" if there are none.
        std::string op_request(std::string_view op, std::span<const std::string_view> args, std::string_view req_id);

        template<TopicRange R>
        std::string op_request(const std::string_view op, const R& topics, const std::string_view req_id) {
            std::vector<std::string_view> args;
            if constexpr (std::ranges::sized_range<const R>) {
                args.reserve(std::ranges::size(topics));
            }
            for (const auto& topic: topics) {
                args.emplace_back(topic);
            }
            return op_request(op, std::span<const std::string_view>(args), req_id);
        }
    }

    // Subscribes to `topics`, e.g. from orderbook_topic(). Spot takes at most 10 topics per
    // request; send more in several.
    template<TopicRange R>
    [[nodiscard]]
    std::string subscribe(const R& topics, const std::string_view req_id = {}) {
        return details::op_request("subscribe", topics, req_id);
    }

    template<TopicRange R>
    [[nodiscard]]
    std::string unsubscribe(const R& topics, const std::string_view req_id = {}) {
        return details::op_request("unsubscribe", topics, req_id);
    }

    // Keeps the connection open: Bybit drops one that is quiet for 10 minutes, and advises a
    // ping every 20 seconds.
    [[nodiscard]]
    std::string ping(std::string_view req_id = {});

    // The signature of an auth request that is valid until `expires`, a Unix time in
    // milliseconds: HMAC-SHA256 of "GET/realtime<expires>" under the API secret, in hex.
    [[nodiscard]]
    std::string auth_signature(std::string_view api_secret, std::chrono::milliseconds expires);

    // Authenticates the private stream; subscribe to private topics once the answer succeeds.
    // `expires` should be a little after now, e.g. now + 10 seconds: Bybit refuses one in the
    // past.
    [[nodiscard]]
    std::string auth(std::string_view api_key, std::string_view api_secret, std::chrono::milliseconds expires, std::string_view req_id = {});
}
