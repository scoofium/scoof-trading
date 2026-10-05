#pragma once

#include <cstdint>

namespace scoof::adapter::bybit::details {
    // Why a Bybit order, execution or position is not converted.
    enum class ExecutionSkip: std::uint8_t {
        not_a_trade, // an execution that pays funding, or settles or delivers a contract
        unsupported, // what the model has no form for: options, hedge-mode positions, and spot
                     // market buys, which Bybit sizes in the quote coin
        invalid,     // values that do not fit the instrument, or ids that do not fit the model's
    };
}
