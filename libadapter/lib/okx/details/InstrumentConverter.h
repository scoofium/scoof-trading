#pragma once

#include <array>
#include <expected>
#include <optional>
#include <string_view>

#include "common/DecimalText.h"
#include "decimal/FixedValue.h"
#include "domain/Currencies.h"
#include "instrument/Instrument.h"
#include "okx/details/SkipReason.h"
#include "okx/msg/InstrumentInfo.h"

namespace scoof::adapter::okx::details {
    // The precision given to a currency first met in an instrument list, which does not say.
    inline constexpr FixedPrecision DEFAULT_CURRENCY_PRECISION = 8;

    // The currencies `info` refers to: base and quote, of the pair for spot and of the
    // underlying ("BTC-USDT") for derivatives, and settlement, empty for spot. Views into `info`.
    [[nodiscard]]
    std::array<std::string_view, 3> currency_symbols(const scoof::okx::InstrumentInfo& info) noexcept;

    // What one contract of `info` is worth in its base currency, for a linear swap or future:
    // its contract value times its multiplier. Nothing for any other instrument.
    [[nodiscard]]
    std::optional<protocol::Decimal> base_per_contract(const scoof::okx::InstrumentInfo& info) noexcept;

    // `info` as the model's instrument: a CurrencyPair for spot, a CryptoPerpetual for a swap, a
    // CryptoFuture for a future. Sizes of linear contracts are in the base currency, see
    // ContractSizes. Its currencies come from `currencies`, which must hold every one of
    // currency_symbols(info).
    [[nodiscard]]
    std::expected<Instrument, SkipReason> to_instrument(const scoof::okx::InstrumentInfo& info, const Currencies& currencies);
}
