#pragma once

#include <cstdint>
#include <optional>
#include <string_view>

namespace scoof::strategies {
    // What an AbsorptionFollow makes of liquidations: of the positions of the side whose flow a
    // level absorbs, longs at the bid, shorts at the ask, within the window.
    enum class LiquidationRule: std::uint8_t {
        Ignore,  // follows a level whether or not they came
        Require, // follows one only if some came: the forced flow it held against
        Avoid,   // follows one only if none came
    };

    // Its name, as a strategy file gives it.
    [[nodiscard]]
    constexpr std::string_view to_string(const LiquidationRule rule) noexcept {
        switch (rule) {
            case LiquidationRule::Ignore:  return "ignore";
            case LiquidationRule::Require: return "require";
            case LiquidationRule::Avoid:   return "avoid";
        }
        return "?";
    }

    // The rule named `name`; nothing for any other.
    [[nodiscard]]
    constexpr std::optional<LiquidationRule> parse_liquidation_rule(const std::string_view name) noexcept {
        for (const LiquidationRule rule: {LiquidationRule::Ignore, LiquidationRule::Require, LiquidationRule::Avoid}) {
            if (name == to_string(rule)) {
                return rule;
            }
        }
        return std::nullopt;
    }
}
