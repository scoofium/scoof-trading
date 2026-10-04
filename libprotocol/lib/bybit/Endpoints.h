#pragma once

#include <format>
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
}
