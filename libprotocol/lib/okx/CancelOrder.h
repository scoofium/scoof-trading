#pragma once

#include <string_view>

namespace scoof::okx {
    // POST /api/v5/trade/cancel-order.
    struct CancelOrder final {
        std::string_view inst_id;
        std::string_view cl_ord_id;
    };
}
