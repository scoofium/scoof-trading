#pragma once

#include <cstdint>
#include <string_view>
#include <optional>

namespace core::algo {
    enum class Instrument: std::uint8_t {
        BTC_EUR,
        ETH_EUR,
    };

    std::string_view to_string(Instrument type) noexcept;

    std::optional<Instrument> from_string(std::string_view name) noexcept;
}