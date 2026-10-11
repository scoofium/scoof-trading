#pragma once

#include <expected>
#include <format>
#include <string>
#include <string_view>
#include <utility>

#include "connect/https/message/HttpsResult.h"
#include "protocol/common/ParseError.h"

namespace scoof::adapter::details {
    // Why a REST response is not usable, as one of `Errc`'s request_failed, http_error,
    // invalid_response or rejected, which HistoryErrc and InstrumentLoadErrc both have.
    template<typename Errc>
    struct RestFailure final {
        Errc errc;
        std::string detail; // for logging: the error, status or the venue's message
    };

    template<typename Errc>
    using RestOutcome = std::expected<std::string_view, RestFailure<Errc>>;

    // The body of a response of status 200, or why there is none.
    template<typename Errc>
    [[nodiscard]]
    RestOutcome<Errc> body_of(const https::HttpsResult& result) {
        if (!result) {
            return std::unexpected(RestFailure<Errc>{Errc::request_failed, std::format("{} ({})", result.error().error.message(), result.error().cause.message())});
        }
        if (result->status != 200) {
            return std::unexpected(RestFailure<Errc>{Errc::http_error, std::format("HTTP {}: {}", result->status, std::string_view(result->body).substr(0, 200))});
        }
        return std::string_view(result->body);
    }

    // The response `parsed` is, if it parsed and the venue did not reject the request; `rejection`
    // says why the venue did, from the response.
    template<typename Errc, typename Response, typename Rejection>
    [[nodiscard]]
    std::expected<const Response*, RestFailure<Errc>> response_of(const std::expected<Response, protocol::ParseError>& parsed, const Rejection& rejection) {
        if (!parsed) {
            return std::unexpected(RestFailure<Errc>{Errc::invalid_response, std::format("{} at '{}'", to_string(parsed.error().errc), parsed.error().field)});
        }
        if (!parsed->ok()) {
            return std::unexpected(RestFailure<Errc>{Errc::rejected, rejection(*parsed)});
        }
        return &*parsed;
    }
}
