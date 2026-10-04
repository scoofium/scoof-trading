#pragma once

#include <expected>
#include <string_view>

#include "bybit/RestResponse.h"
#include "bybit/msg/InstrumentInfo.h"
#include "common/ParseBuffers.h"
#include "common/ParseError.h"

namespace scoof::bybit {
    using protocol::ParseErrc;
    using protocol::ParseError;

    // Reads the bodies of Bybit's V5 REST responses, one method per endpoint. Does no IO; feed it
    // what the HTTP client received.
    //
    // A parser keeps its buffers between calls, so reuse one rather than make one per response.
    // Not thread-safe; give each thread its own.
    class RestParser final {
    public:
        // GET /v5/market/instruments-info, see instruments_info_target(). The result owns all its
        // data; nothing refers to `json`.
        [[nodiscard]]
        std::expected<RestResponse<InstrumentsPage>, ParseError> instruments(std::string_view json);

    private:
        protocol::ParseBuffers _buffers;
    };
}
