#pragma once

#include <optional>
#include <string_view>

#include "adapter/binance/protocol/enums/KlineInterval.h"
#include "model/bar/BarSpecification.h"
#include "model/domain/InstrumentId.h"

namespace scoof::adapter::binance {
    // Binance's API types, of its protocol/; `binance::` here is this adapter.
    namespace api = scoof::binance;

    // The venue of every Binance instrument id.
    inline constexpr std::string_view VENUE = "BINANCE";

    // The engine's id of the USDⓈ-M contract `symbol`: "<symbol>-LINEAR.BINANCE", e.g.
    // "BTCUSDT-LINEAR.BINANCE", or "BTCUSDT_261225-LINEAR.BINANCE" of a quarterly future. The
    // market is part of it, as Binance uses one symbol in several of its APIs: BTCUSDT is both a
    // spot pair and a perpetual, so that its spot can be added as "-SPOT" beside it. Nothing if
    // it does not fit an id.
    [[nodiscard]]
    std::optional<InstrumentId> instrument_id(std::string_view symbol);

    // What instrument_id() made `id` from; nothing for an id of another venue, or of another
    // market than USDⓈ-M futures. It views `id`, which must outlive it.
    [[nodiscard]]
    std::optional<std::string_view> binance_symbol(const InstrumentId& id) noexcept;

    // Binance's kline interval of bars made to `spec`: last-price bars of 1, 3, 5, 15, 30, 60,
    // 120, 240, 360, 480 or 720 minutes, or a day, in any unit (60-MINUTE and 1-HOUR alike).
    // Nothing for any other. Klines of 3 days, a week and a month have no BarSpecification: a
    // week's open on Mondays and a month's on its first, where the model's bars of 7 or 30 days
    // would not.
    [[nodiscard]]
    std::optional<api::KlineInterval> kline_interval(const BarSpecification& spec) noexcept;

    // The bars of `interval`, in its own unit: 5-MINUTE-LAST, 4-HOUR-LAST, 1-DAY-LAST. Nothing
    // for those of 3 days, a week and a month.
    [[nodiscard]]
    std::optional<BarSpecification> bar_specification(api::KlineInterval interval) noexcept;
}
