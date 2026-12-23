#pragma once

#include <chrono>
#include <optional>
#include <string>

namespace scoof::okx {
    // OKX's answer, per order, to a request to place, amend or cancel it. A request it took
    // may still fail for its order: s_code says so, and s_msg why, as "51008 Order failed.
    // Insufficient balance". What then becomes of the order comes on channel "orders".
    struct OrderAck final {
        std::string ord_id; // empty when the order was not placed
        int s_code = 0;
        std::string s_msg;
        std::optional<std::chrono::milliseconds> ts{}; // when OKX's system answered

        [[nodiscard]]
        bool ok() const noexcept {
            return s_code == 0;
        }
    };
}
