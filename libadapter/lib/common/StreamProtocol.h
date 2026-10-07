#pragma once

#include <chrono>
#include <cstddef>
#include <functional>
#include <span>
#include <string>
#include <string_view>

namespace scoof::adapter {
    // How a venue's stream takes requests: what a StreamConnection needs to know to subscribe,
    // keep the connection alive and log in, with the frames written by the venue's protocol code.
    struct StreamProtocol final {
        // A request of `topics`, at most max_topics_per_frame, with `request_id`, which the
        // venue's answer to it carries back; empty for an unsubscribe, whose answer is not used.
        using Request = std::function<std::string(std::span<const std::string> topics, std::string_view request_id)>;

        // A frame subscribing to `topics`.
        Request subscribe{};
        // A frame unsubscribing from `topics`.
        Request unsubscribe{};
        std::size_t max_topics_per_frame = 10;

        // Sent every ping_interval while connected, so that the venue does not drop a quiet
        // connection.
        std::string ping{};
        std::chrono::milliseconds ping_interval = std::chrono::seconds(20);

        // For private streams: the frame logging in, sent first on every connection. Nothing is
        // subscribed until the owner, having read the answer, calls logged_in().
        std::function<std::string()> login{};
    };
}
