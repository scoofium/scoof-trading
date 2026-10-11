#pragma once

#include <string>

#include "live/execution/OrderConversionErrc.h"

namespace scoof::live {
    // Why an order, or a change to one, cannot be made into a venue's request.
    struct OrderConversionError final {
        OrderConversionErrc errc = OrderConversionErrc::unsupported_order;
        std::string detail; // for people, and the reason the order is rejected with
    };
}
