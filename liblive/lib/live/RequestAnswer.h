#pragma once

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>

namespace scoof::live {
    // What a venue's answer to a request about an order came to.
    struct RequestAnswer final {
        enum class Outcome: std::uint8_t {
            taken,
            refused,
            unknown, // the venue may have acted on it
        };

        Outcome outcome = Outcome::unknown;
        std::string reason{};             // why, unless taken
        std::string venue_order_id{};     // of a placed order, if the answer says
        std::optional<std::chrono::milliseconds> ts{}; // when the venue answered, if it says
    };
}
