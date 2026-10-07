#pragma once

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <vector>

#include <boost/asio/ip/tcp.hpp>

namespace scoof::net::detail {
    // The addresses in the resolver's order, but alternating between IPv6 and IPv4 from the
    // first one's family on, as RFC 8305 does, so that a family that does not work here is not
    // tried address after address before the other.
    //
    // Clients connect to them one at a time, each attempt given attempt_timeout(): an address
    // that drops packets, rather than refusing, would otherwise take the operating system's
    // whole connect timeout, about 21 seconds on Windows, before the next is tried. A TLS client
    // moves on after a failed handshake too: a path that drops large packets, as an IPv6 one
    // with a black hole for path MTU discovery does, lets TCP connect and then loses the
    // server's certificate.
    [[nodiscard]]
    inline std::vector<boost::asio::ip::tcp::endpoint> interleave_families(const boost::asio::ip::tcp::resolver::results_type& results) {
        std::vector<boost::asio::ip::tcp::endpoint> first;
        std::vector<boost::asio::ip::tcp::endpoint> other;
        for (const auto& entry: results) {
            const auto endpoint = entry.endpoint();
            (first.empty() || endpoint.protocol() == first.front().protocol() ? first : other).push_back(endpoint);
        }

        std::vector<boost::asio::ip::tcp::endpoint> endpoints;
        endpoints.reserve(first.size() + other.size());
        for (std::size_t i = 0; i < std::max(first.size(), other.size()); ++i) {
            if (i < first.size()) {
                endpoints.push_back(first[i]);
            }
            if (i < other.size()) {
                endpoints.push_back(other[i]);
            }
        }
        return endpoints;
    }

    // The longest a TCP connect waits while other addresses are left to try: it takes a round
    // trip, well under this even across the world, so one that has not answered by then most
    // likely never will.
    inline constexpr std::chrono::seconds MAX_ATTEMPT_WAIT{2};

    // The same for a TLS handshake, which takes two round trips and the certificate chain.
    inline constexpr std::chrono::seconds MAX_HANDSHAKE_WAIT{5};

    // How long to wait for the next of `attempts_left` attempts, `time_left` being all the time
    // left for connecting: a share of it, at most `max_wait`, except for the last attempt, which
    // takes the rest, so that a slow network still connects.
    [[nodiscard]]
    inline std::chrono::steady_clock::duration attempt_timeout(const std::chrono::steady_clock::duration time_left, const std::size_t attempts_left,
                                                               const std::chrono::steady_clock::duration max_wait = MAX_ATTEMPT_WAIT) noexcept {
        const auto left = std::max(time_left, std::chrono::steady_clock::duration::zero());
        if (attempts_left <= 1) {
            return left;
        }
        return std::min<std::chrono::steady_clock::duration>(left / static_cast<std::chrono::steady_clock::rep>(attempts_left), max_wait);
    }
}
