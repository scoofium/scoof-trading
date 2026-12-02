#pragma once

#include <cstdint>
#include <expected>
#include <format>
#include <string_view>

#include "cli/OptionError.h"

namespace scoof::cli {
    // The venues the programs that reach one, the collector and the downloader, can be told
    // (--venue), each with the instrument it is of unless told another. Only the names: each
    // program links the venues' adapters itself.
    enum class Venue: std::uint8_t {
        binance,
        bybit,
        okx,
    };

    // As --venue names it.
    [[nodiscard]]
    constexpr std::string_view to_string(const Venue venue) noexcept {
        switch (venue) {
            case Venue::binance: return "binance";
            case Venue::bybit:   return "bybit";
            case Venue::okx:     return "okx";
        }
        return "?";
    }

    // What a program does of `venue` when told no instrument: its linear perpetual of BTC.
    [[nodiscard]]
    constexpr std::string_view default_instrument(const Venue venue) noexcept {
        switch (venue) {
            case Venue::binance: return "BTCUSDT-LINEAR.BINANCE";
            case Venue::bybit:   return "BTCUSDT-LINEAR.BYBIT";
            case Venue::okx:     return "BTC-USDT-SWAP.OKX";
        }
        return "?";
    }

    // The venues, and what each does by default, for a program's usage.
    inline constexpr std::string_view VENUES_USAGE = "  venues: binance, bybit, okx, each of an instrument of its own by default,\n"
                                                     "          BTCUSDT-LINEAR.BINANCE, BTCUSDT-LINEAR.BYBIT and BTC-USDT-SWAP.OKX";

    // The venue --venue's `value` names.
    [[nodiscard]]
    inline std::expected<Venue, OptionError> parse_venue(const std::string_view name, const std::string_view value) {
        for (const Venue venue: {Venue::binance, Venue::bybit, Venue::okx}) {
            if (value == to_string(venue)) {
                return venue;
            }
        }
        return std::unexpected(OptionError{OptionErrc::invalid_value, std::format("{} {}: no such venue: binance, bybit or okx", name, value)});
    }
}
