#pragma once

#include <cstdint>
#include <expected>
#include <functional>
#include <string>
#include <vector>

namespace scoof::adapter::bybit {
    enum class HistoryErrc: std::uint8_t {
        request_failed,     // no response: the connection or TLS failed, or it timed out
        http_error,         // a status other than 200, e.g. 403 where Bybit is blocked
        invalid_response,   // a body that is not what Bybit sends
        rejected,           // Bybit answered with a non-zero retCode
        unknown_instrument, // not among the instruments loaded
        cancelled,          // the feed was reset first
    };

    // Why a history request failed.
    struct HistoryError final {
        HistoryErrc errc = HistoryErrc::request_failed;
        std::string detail; // for logging: the error, status or retMsg
    };

    // A history request's data, oldest first, or why there is none.
    template<typename T>
    using HistoryOutcome = std::expected<std::vector<T>, HistoryError>;

    template<typename T>
    using HistoryDone = std::move_only_function<void(HistoryOutcome<T>)>;
}
