#pragma once

#include <cstdint>
#include <optional>
#include <string_view>

namespace scoof::binance {
    // One order of `symbol`, to cancel or look up: by its client id if given, else by
    // Binance's order id.
    struct OrderRef final {
        std::string_view symbol;
        std::string_view orig_client_order_id{};
        std::optional<std::uint64_t> order_id{};
    };
}
