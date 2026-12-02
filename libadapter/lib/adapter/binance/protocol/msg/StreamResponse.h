#pragma once

#include <cstdint>
#include <optional>
#include <string>

namespace scoof::binance {
    // The answer to a SUBSCRIBE or UNSUBSCRIBE, with the request's id: {"result":null,"id":1};
    // or Binance's refusal of a frame it could not take, with a code and why, and the id if it
    // read one. Binance takes a stream name it does not have, sending it nothing.
    struct StreamResponse final {
        std::optional<std::uint64_t> id{};
        std::optional<int> code{}; // a refusal's
        std::string msg;
    };
}
