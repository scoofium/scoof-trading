#pragma once

#include <optional>
#include <string_view>

#include "bar/BarSpecification.h"
#include "bybit/enums/Category.h"
#include "bybit/enums/KlineInterval.h"
#include "domain/InstrumentId.h"

namespace scoof::adapter::bybit {
    // Bybit's API types, from libprotocol; `bybit::` here is this adapter.
    namespace api = scoof::bybit;

    // The venue of every Bybit instrument id.
    inline constexpr std::string_view VENUE = "BYBIT";

    // The engine's id of Bybit's `symbol` in `category`: "<symbol>-<CATEGORY>.BYBIT", e.g.
    // "BTCUSDT-LINEAR.BYBIT". The category is part of it, as Bybit uses one symbol in several:
    // BTCUSDT is both a spot pair and a linear perpetual. Nothing if it does not fit an id.
    [[nodiscard]]
    std::optional<InstrumentId> instrument_id(api::Category category, std::string_view symbol);

    // A Bybit symbol and the category it is in.
    struct BybitSymbol final {
        api::Category category = api::Category::Linear;
        std::string_view symbol; // a view into the InstrumentId it was read from
    };

    // What instrument_id() made `id` from; nothing for an id of another venue, or without a
    // category. The symbol views `id`, which must outlive it.
    [[nodiscard]]
    std::optional<BybitSymbol> bybit_symbol(const InstrumentId& id) noexcept;

    // Bybit's kline interval of bars made to `spec`: last-price bars of 1, 3, 5, 15, 30, 60,
    // 120, 240, 360 or 720 minutes, or a day, in any unit (60-MINUTE and 1-HOUR alike). Nothing
    // for any other; weekly and monthly klines have no BarSpecification.
    [[nodiscard]]
    std::optional<api::KlineInterval> kline_interval(const BarSpecification& spec) noexcept;

    // The bars of `interval`, in its own unit: 5-MINUTE-LAST, 4-HOUR-LAST, 1-DAY-LAST. Nothing
    // for weekly and monthly klines.
    [[nodiscard]]
    std::optional<BarSpecification> bar_specification(api::KlineInterval interval) noexcept;
}
