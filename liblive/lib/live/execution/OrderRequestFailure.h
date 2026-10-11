#pragma once

#include <string>

#include "live/execution/OrderRequest.h"
#include "model/domain/Identifier.h"

namespace scoof::live {
    // A request about an order that came to nothing the order's events tell: a modify or cancel
    // the venue refused, or the client could not send, which leaves the order as it was; or a
    // request whose outcome is unknown.
    struct OrderRequestFailure final {
        ClientOrderId client_order_id;
        OrderRequest request = OrderRequest::submit;
        std::string reason;
        // The venue may have acted on it: its answer was lost, or said it did not know in time.
        // Only what comes on the private stream, or asking the venue, tells; a submitted order
        // stays submitted until then.
        bool outcome_unknown = false;
    };
}
