#pragma once

#include <cstdint>
#include <optional>
#include <string_view>

namespace core::algo {
    enum class Currency: std::uint8_t {
        BTC,
        EUR,
        USDT,
        ETH,
    };

    [[nodiscard]]
    std::string_view to_string(Currency currency) noexcept;

    [[nodiscard]]
    std::optional<Currency> to_currency(std::string_view name) noexcept;
}