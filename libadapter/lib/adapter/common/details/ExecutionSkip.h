#pragma once

#include <cstdint>

namespace scoof::adapter::details {
    // Why a venue's order, fill or position is not converted.
    enum class ExecutionSkip: std::uint8_t {
        not_a_trade, // an execution that pays funding, or settles or delivers a contract
        no_fill,     // an order update that reports no fill: none of it to convert to one
        unsupported, // what the model has no form for: options, hedge-mode positions, and spot
                     // market buys, which venues size in the quote currency
        invalid,     // values that do not fit the instrument, or ids that do not fit the model's
    };
}
