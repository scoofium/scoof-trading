#pragma once

#include <format>
#include <iterator>
#include <string>
#include <string_view>

#include "bybit/enums/Category.h"

namespace scoof::bybit {
    // Where the WebSocket streams are; connecting to them is up to the caller.
    inline constexpr std::string_view MAINNET_STREAM_HOST = "stream.bybit.com";
    inline constexpr std::string_view TESTNET_STREAM_HOST = "stream-testnet.bybit.com";

    // The path of the public stream of `category`, e.g. "/v5/public/linear".
    [[nodiscard]]
    inline std::string public_stream_path(const Category category) {
        return std::format("/v5/public/{}", to_string(category));
    }

    inline constexpr std::string_view PRIVATE_STREAM_PATH = "/v5/private";

    // Where the REST API is, over HTTPS.
    inline constexpr std::string_view MAINNET_REST_HOST = "api.bybit.com";
    inline constexpr std::string_view TESTNET_REST_HOST = "api-testnet.bybit.com";

    // The target, path and query, of GET /v5/market/instruments-info for one page of `category`,
    // read by RestParser::instruments(). `cursor` is the previous page's next_page_cursor, empty
    // for the first page; Bybit writes it already URL-encoded, so it goes in as it is. Pages hold
    // the most Bybit allows, 1000; spot does not page and answers with every instrument at once.
    [[nodiscard]]
    inline std::string instruments_info_target(const Category category, const std::string_view cursor = {}) {
        std::string target = std::format("/v5/market/instruments-info?category={}", to_string(category));
        if (category != Category::Spot) {
            target += "&limit=1000";
        }
        if (!cursor.empty()) {
            std::format_to(std::back_inserter(target), "&cursor={}", cursor);
        }
        return target;
    }
}
