#pragma once

#include <array>
#include <expected>
#include <string_view>

#include "adapter/bybit/protocol/enums/Category.h"
#include "adapter/bybit/protocol/msg/InstrumentInfo.h"
#include "adapter/common/details/InstrumentConversion.h"
#include "model/domain/Currencies.h"
#include "model/instrument/Instrument.h"

namespace scoof::adapter::bybit::details {
    using adapter::details::SkipReason;

    // The currencies `info` refers to: base, quote, and settlement, which may repeat one of the
    // others or be empty for spot.
    [[nodiscard]]
    std::array<std::string_view, 3> currency_symbols(const scoof::bybit::InstrumentInfo& info) noexcept;

    // `info`, listed in `category`, as the model's instrument: a CurrencyPair for spot, a
    // CryptoPerpetual for a linear perpetual; dated futures, inverse contracts and options are
    // unsupported.
    // Its currencies come from `currencies`, which must hold every one of currency_symbols(info).
    [[nodiscard]]
    std::expected<Instrument, SkipReason> to_instrument(scoof::bybit::Category category, const scoof::bybit::InstrumentInfo& info, const Currencies& currencies);
}
