#pragma once

#include <string>

namespace scoof::bybit {
    // Bybit's answer to a request to place, amend or cancel an order that it took: the order's
    // ids. What then becomes of the order comes on topic "order".
    struct OrderAck final {
        std::string order_id;
        std::string order_link_id;
    };
}
