#pragma once

#include <cstdint>
#include <string_view>
#include <optional>

#include "Currency.h"

namespace core::algo {
    enum class Instrument: std::uint8_t {
        BTC_USDT,
        ETH_EUR,
    };

    [[nodiscard]]
    std::string_view to_string(Instrument inst) noexcept;

    [[nodiscard]]
    std::optional<Instrument> to_instrument(std::string_view name) noexcept;

    [[nodiscard]]
    std::pair<Currency, Currency> to_currencies(Instrument inst) noexcept;
}
