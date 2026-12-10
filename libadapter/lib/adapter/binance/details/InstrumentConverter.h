#pragma once

#include <array>
#include <expected>
#include <string_view>

#include "adapter/binance/protocol/msg/SymbolInfo.h"
#include "adapter/common/details/InstrumentConversion.h"
#include "model/domain/Currencies.h"
#include "model/instrument/Instrument.h"

namespace scoof::adapter::binance::details {
    using adapter::details::SkipReason;

    // The currencies `info` refers to: base, quote, and margin, in which it settles, which
    // usually repeats the quote.
    [[nodiscard]]
    std::array<std::string_view, 3> currency_symbols(const scoof::binance::SymbolInfo& info) noexcept;

    // `info` as the model's instrument: a CryptoPerpetual of a perpetual; unsupported for a
    // future delivered at the end of its month or quarter, which the model does not take, and
    // for a contract type Binance names that the parser does not know; closed for one delivered
    // or delisted. Its
    // currencies come from `currencies`, which must hold every one of currency_symbols(info).
    [[nodiscard]]
    std::expected<Instrument, SkipReason> to_instrument(const scoof::binance::SymbolInfo& info, const Currencies& currencies);
}
