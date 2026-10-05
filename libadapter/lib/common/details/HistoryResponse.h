#pragma once

#include <expected>
#include <format>
#include <string>
#include <string_view>
#include <utility>

#include "common/HistoryError.h"
#include "https/HttpsResult.h"

namespace scoof::adapter::details {
    [[nodiscard]]
    inline std::unexpected<HistoryError> history_error(const HistoryErrc errc, std::string detail) {
        return std::unexpected(HistoryError{.errc = errc, .detail = std::move(detail)});
    }

    // The body of a history response of status 200, or why there is none.
    [[nodiscard]]
    inline std::expected<std::string_view, HistoryError> history_body(const https::HttpsResult& result) {
        if (!result) {
            return history_error(HistoryErrc::request_failed, std::format("{} ({})", result.error().error.message(), result.error().cause.message()));
        }
        if (result->status != 200) {
            return history_error(HistoryErrc::http_error, std::format("HTTP {}: {}", result->status, std::string_view(result->body).substr(0, 200)));
        }
        return std::string_view(result->body);
    }
}
