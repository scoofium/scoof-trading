#pragma once

#include <string_view>

#include "adapter/bybit/protocol/Endpoints.h"
#include "adapter/common/Environment.h"

namespace scoof::adapter::bybit {
    // Which of Bybit's systems to trade on, the venues' common environments, all of which it
    // has; each takes only the API keys made for it.
    //
    // - mainnet: the real one.
    // - testnet: a system of its own, with its own market, thin and unlike the real one.
    // - demo: demo trading, paper trading on the real market. Its orders, private stream and
    //   REST API are its own, but its market data is mainnet's, so the public streams stay
    //   there; its keys are made in a mainnet account switched to demo trading.
    using adapter::Environment;

    // Where `environment`'s REST API is, for its private requests: orders, positions, the wallet.
    [[nodiscard]]
    constexpr std::string_view rest_host(const Environment environment) noexcept {
        switch (environment) {
            case Environment::mainnet:
                return scoof::bybit::MAINNET_REST_HOST;
            case Environment::testnet:
                return scoof::bybit::TESTNET_REST_HOST;
            case Environment::demo:
                return scoof::bybit::DEMO_REST_HOST;
        }
        return scoof::bybit::MAINNET_REST_HOST;
    }

    // Where `environment`'s market data comes from, over REST: mainnet's for demo trading.
    [[nodiscard]]
    constexpr std::string_view market_rest_host(const Environment environment) noexcept {
        return environment == Environment::testnet ? scoof::bybit::TESTNET_REST_HOST : scoof::bybit::MAINNET_REST_HOST;
    }
}
