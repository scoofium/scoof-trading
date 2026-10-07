#pragma once

#include <optional>
#include <string_view>

#include "bar/BarSpecification.h"
#include "domain/InstrumentId.h"
#include "okx/enums/InstType.h"

namespace scoof::adapter::okx {
    // OKX's API types, from libprotocol; `okx::` here is this adapter.
    namespace api = scoof::okx;

    // The venue of every OKX instrument id.
    inline constexpr std::string_view VENUE = "OKX";

    // The engine's id of OKX's `inst_id`: "<inst_id>.OKX", e.g. "BTC-USDT-SWAP.OKX". OKX's ids
    // are unique across its instrument types already; spot and margin trading share one.
    // Nothing if it does not fit an id.
    [[nodiscard]]
    std::optional<InstrumentId> instrument_id(std::string_view inst_id) noexcept;

    // The inst_id instrument_id() made `id` from, a view into `id`; nothing for another venue's.
    [[nodiscard]]
    std::optional<std::string_view> inst_id(const InstrumentId& id) noexcept;

    // OKX's candle bar of bars made to `spec`: last-price bars of 1 second; 1, 3, 5, 15 or 30
    // minutes; 1, 2, 4, 6 or 12 hours; or 1, 2 or 3 days, in any unit. From 6 hours on, the
    // UTC-aligned bars ("6Hutc"), as OKX's own align to Hong Kong time. Nothing for any other.
    [[nodiscard]]
    std::optional<std::string_view> candle_bar(const BarSpecification& spec) noexcept;

    // The bars of `bar`, in its own unit: "5m" is 5-MINUTE-LAST. Nothing for a bar candle_bar()
    // does not give, such as weekly ones or those aligned to Hong Kong time.
    [[nodiscard]]
    std::optional<BarSpecification> bar_specification(std::string_view bar) noexcept;
}
