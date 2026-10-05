#pragma once

#include <cstdint>

namespace scoof::adapter::okx::details {
    // Why an OKX order push, or position, is not converted.
    enum class ExecutionSkip: std::uint8_t {
        no_fill,     // an order push that reports no fill: none of it to convert to one
        unsupported, // what the model has no form for: options, margin and long/short-mode
                     // positions, market-maker-protection orders, and spot market buys, which OKX
                     // sizes in the quote currency
        invalid,     // values that do not fit the instrument, or ids that do not fit the model's
    };
}
