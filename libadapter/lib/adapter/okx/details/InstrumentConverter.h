#pragma once

#include <array>
#include <expected>
#include <optional>
#include <string_view>

#include "adapter/common/details/InstrumentConversion.h"
#include "adapter/okx/protocol/msg/InstrumentInfo.h"
#include "model/domain/Currencies.h"
#include "model/instrument/Instrument.h"
#include "tools/protocol/DecimalText.h"

namespace scoof::adapter::okx::details {
    using adapter::details::SkipReason;

    // The currencies `info` refers to: base and quote, of the pair for spot and of the
    // underlying ("BTC-USDT") for derivatives, and settlement, empty for spot. Views into `info`.
    [[nodiscard]]
    std::array<std::string_view, 3> currency_symbols(const scoof::okx::InstrumentInfo& info) noexcept;

    // What one contract of `info` is worth in its base currency, for a linear swap or future:
    // its contract value times its multiplier. Nothing for any other instrument.
    [[nodiscard]]
    std::optional<protocol::Decimal> base_per_contract(const scoof::okx::InstrumentInfo& info) noexcept;

    // `info` as the model's instrument: a CurrencyPair for spot, a CryptoPerpetual for a swap, a
    // CryptoFuture for a future; margin, the spot instrument again, options and OKX's test
    // instruments are unsupported, and so are inverse contracts. A contract's sizes are in the
    // base currency, its contract size base_per_contract(), see ContractSizing.h. Its currencies
    // come from `currencies`, which must hold every one of currency_symbols(info).
    [[nodiscard]]
    std::expected<Instrument, SkipReason> to_instrument(const scoof::okx::InstrumentInfo& info, const Currencies& currencies);
}
