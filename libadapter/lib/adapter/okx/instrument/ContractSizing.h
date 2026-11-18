#pragma once

#include <optional>

#include "adapter/common/details/Decimals.h"
#include "model/domain/Quantity.h"
#include "model/instrument/Instrument.h"
#include "tools/decimal/FixedCast.h"

namespace scoof::adapter::okx {
    // OKX sizes swaps and futures in contracts, and the model in the base currency, as for spot:
    // these convert one to the other by the instrument's contract size (contract_size_of()).
    // Spot, which has none, is sized alike on both sides.

    // `size`, as OKX sizes `instrument`, as the model sizes it, at its size precision: times its
    // contract size, if it has one. Nothing for a size below zero, or one that does not fit the
    // precision exactly, or overflows.
    [[nodiscard]]
    inline std::optional<Quantity<>> quantity_of(const Instrument& instrument, const protocol::Decimal size) noexcept {
        const auto contract = contract_size_of(instrument);
        if (!contract) {
            return adapter::details::quantity(spec_of(instrument), size);
        }
        const auto per_contract = checked_fixed_cast<protocol::Decimal>(*contract);
        const auto base = per_contract ? adapter::details::product(size, *per_contract) : std::nullopt;
        return base ? adapter::details::quantity(spec_of(instrument), *base) : std::nullopt;
    }

    // The inverse of quantity_of(): `quantity`, as the model sizes `instrument`, as OKX sizes it,
    // in contracts if it has a contract size: 0.015 BTC of 0.01 BTC contracts is 1.5. Nothing
    // when the contracts have no exact decimal, as 0.01 BTC of 0.03 BTC contracts; whether OKX
    // takes the size, a multiple of its lot, is OKX's to say.
    [[nodiscard]]
    inline std::optional<protocol::Decimal> contracts_of(const Instrument& instrument, const Quantity<> quantity) noexcept {
        const auto size = checked_fixed_cast<protocol::Decimal>(quantity);
        const auto contract = contract_size_of(instrument);
        if (!size || !contract) {
            return size;
        }
        const auto per_contract = checked_fixed_cast<protocol::Decimal>(*contract);
        return per_contract ? adapter::details::quotient(*size, *per_contract) : std::nullopt;
    }
}
