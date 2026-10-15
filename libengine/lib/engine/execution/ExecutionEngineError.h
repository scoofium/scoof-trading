#pragma once

#include <cstdint>
#include <string_view>

namespace scoof {
    // Why the execution engine, or a strategy through it, did not take an order command.
    enum class ExecutionEngineError: std::uint8_t {
        NoClient,          // no client is routed for the order's venue, nor named, nor default; or none given
        DuplicateClient,   // a client with this id is registered already
        DuplicateOrder,    // an order with its client id is known already
        UnknownOrder,      // no order has that client id
        OrderClosed,       // the order is closed: nothing to modify or cancel
        NothingToModify,   // a ModifyOrder that changes nothing
        UnknownInstrument, // the instrument is not among those loaded
        InvalidOrder,      // terms the instrument rejects: a size or price finer than it allows, say
        InvalidState,      // not running
        RiskDenied,        // the pre-trade check denied it; it says why
    };

    // In words, for error messages, such as a strategy's when an order was not submitted.
    [[nodiscard]]
    constexpr std::string_view to_string(const ExecutionEngineError error) noexcept {
        switch (error) {
            case ExecutionEngineError::NoClient:          return "no client";
            case ExecutionEngineError::DuplicateClient:   return "duplicate client";
            case ExecutionEngineError::DuplicateOrder:    return "duplicate order";
            case ExecutionEngineError::UnknownOrder:      return "unknown order";
            case ExecutionEngineError::OrderClosed:       return "order closed";
            case ExecutionEngineError::NothingToModify:   return "nothing to modify";
            case ExecutionEngineError::UnknownInstrument: return "unknown instrument";
            case ExecutionEngineError::InvalidOrder:      return "invalid order";
            case ExecutionEngineError::InvalidState:      return "not running";
            case ExecutionEngineError::RiskDenied:        return "denied by the risk engine";
        }
        return "?";
    }
}
