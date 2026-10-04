#pragma once

#include <array>
#include <cstdint>
#include <expected>
#include <string_view>

#include "bybit/msg/InstrumentInfo.h"
#include "decimal/FixedValue.h"
#include "domain/Currencies.h"
#include "instrument/Instrument.h"

namespace scoof::adapter::bybit::details {
    namespace api = scoof::bybit;

    // Why an instrument Bybit lists is not converted.
    enum class SkipReason: std::uint8_t {
        unsupported, // options, which the model has no type for yet
        closed,      // no longer trading
        invalid,     // limits or currencies the model rejects, e.g. a tick size of zero
    };

    // The precision given to a currency first met in an instrument list, which does not say;
    // enough for every amount Bybit sends. Coin info, when loaded, replaces it.
    inline constexpr FixedPrecision DEFAULT_CURRENCY_PRECISION = 8;

    // The currencies `info` refers to: base, quote, and settlement, which may repeat one of the
    // others or be empty for spot.
    [[nodiscard]]
    std::array<std::string_view, 3> currency_symbols(const api::InstrumentInfo& info) noexcept;

    // `info`, listed in `category`, as the model's instrument: a CurrencyPair for spot, a
    // CryptoPerpetual or CryptoFuture for linear and inverse contracts. Its currencies come from
    // `currencies`, which must hold every one of currency_symbols(info).
    [[nodiscard]]
    std::expected<Instrument, SkipReason> to_instrument(api::Category category, const api::InstrumentInfo& info, const Currencies& currencies);
}
