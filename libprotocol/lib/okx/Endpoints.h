#pragma once

#include <format>
#include <string>
#include <string_view>

#include "okx/enums/InstType.h"

namespace scoof::okx {
    // Where the WebSocket streams are; connecting to them is up to the caller. The demo
    // (paper trading) streams take the same requests, with demo API keys.
    inline constexpr std::string_view STREAM_HOST = "ws.okx.com";
    inline constexpr std::string_view DEMO_STREAM_HOST = "wspap.okx.com";
    inline constexpr std::string_view STREAM_PORT = "8443";

    // Market data: tickers, trades, order books.
    inline constexpr std::string_view PUBLIC_STREAM_PATH = "/ws/v5/public";
    // Orders, positions and the account, after login.
    inline constexpr std::string_view PRIVATE_STREAM_PATH = "/ws/v5/private";
    // Candles and unmerged trades, among others.
    inline constexpr std::string_view BUSINESS_STREAM_PATH = "/ws/v5/business";

    // Where the REST API is, over HTTPS. The demo uses the same host, with the header
    // "x-simulated-trading: 1".
    inline constexpr std::string_view REST_HOST = "www.okx.com";

    // The target, path and query, of GET /api/v5/public/instruments for every instrument of
    // `inst_type`, read by RestParser::instruments(). It does not page.
    [[nodiscard]]
    inline std::string instruments_target(const InstType inst_type) {
        return std::format("/api/v5/public/instruments?instType={}", to_string(inst_type));
    }
}
