#pragma once

#include <string_view>

#include "adapter/binance/protocol/Endpoints.h"
#include "adapter/common/Environment.h"

namespace scoof::adapter::binance {
    // Which of Binance's systems to trade on, of the venues' common environments: mainnet, the
    // real one, and testnet, a system of its own with its own market, thin and unlike the real
    // one, whose hosts Binance names "demo-". It has no demo trading of the real market apart
    // from that, so demo is none of its.
    using adapter::Environment;

    // Whether Binance has `environment`.
    [[nodiscard]]
    constexpr bool has_environment(const Environment environment) noexcept {
        return environment != Environment::demo;
    }

    // Where `environment`'s REST API is, for market data and the account alike; mainnet's for
    // one Binance has not.
    [[nodiscard]]
    constexpr std::string_view rest_host(const Environment environment) noexcept {
        return environment == Environment::testnet ? scoof::binance::TESTNET_REST_HOST : scoof::binance::MAINNET_REST_HOST;
    }

    // Where `environment`'s streams are, as rest_host().
    [[nodiscard]]
    constexpr std::string_view stream_host(const Environment environment) noexcept {
        return environment == Environment::testnet ? scoof::binance::TESTNET_STREAM_HOST : scoof::binance::MAINNET_STREAM_HOST;
    }
}
