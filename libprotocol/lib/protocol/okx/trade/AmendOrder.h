#pragma once

#include <optional>
#include <string_view>

#include "protocol/common/DecimalText.h"

namespace scoof::okx {
    // New terms for an open order, those given: POST /api/v5/trade/amend-order. The new size is
    // the order's whole size, what has filled included.
    struct AmendOrder final {
        std::string_view inst_id;
        std::string_view cl_ord_id;
        std::optional<protocol::Decimal> new_size{};
        std::optional<protocol::Decimal> new_price{};
        std::string_view req_id{}; // comes back in the answer; may be empty
    };
}
