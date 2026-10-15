#pragma once

#include <cstdint>
#include <optional>
#include <string_view>

#include "tools/str/NameFormatter.h"

namespace scoof::adapter {
    // Which of a venue's systems to trade on; each venue has some of them, and takes only the
    // API keys made for each.
    //
    // - mainnet: the real one, real money.
    // - testnet: a system of its own, with its own market.
    // - demo: paper trading, on the real market, or on the venue's simulation of it.
    enum class Environment: std::uint8_t {
        mainnet,
        testnet,
        demo,
    };

    // Its name, as the command line takes it and reports say it.
    [[nodiscard]]
    constexpr std::string_view to_string(const Environment environment) noexcept {
        switch (environment) {
            case Environment::mainnet: return "mainnet";
            case Environment::testnet: return "testnet";
            case Environment::demo:    return "demo";
        }
        return "?";
    }

    // The environment named `name`, as to_string() writes it.
    [[nodiscard]]
    constexpr std::optional<Environment> parse_environment(const std::string_view name) noexcept {
        for (const Environment environment: {Environment::mainnet, Environment::testnet, Environment::demo}) {
            if (to_string(environment) == name) {
                return environment;
            }
        }
        return std::nullopt;
    }
}

template<>
struct std::formatter<scoof::adapter::Environment>: scoof::NameFormatter<scoof::adapter::Environment> {};
