#pragma once

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <optional>

#include "model/domain/InstrumentId.h"
#include "model/domain/Money.h"
#include "model/domain/Quantity.h"
#include "model/position/PositionSide.h"

namespace scoof::sim {
    // One trade of a backtest, there and back: a position from when it opened, from none or
    // by reversing another, to when it was closed, or reversed in turn; or left open at the
    // end. What a backtest's results are counted in.
    struct RoundTrip final {
        InstrumentId instrument;
        PositionSide side = PositionSide::Flat; // long or short
        Quantity<> quantity;                    // the most it held
        std::chrono::milliseconds opened{};
        std::chrono::milliseconds closed{};     // when it ended; the last fill's time if still open
        double entry_price = 0.0;               // the average it was entered at, for reading
        double exit_price = 0.0;                // the average it was left at; zero if nothing of it closed
        Money<> profit;                         // made on what closed, before commissions
        Money<> commission;                     // charged on its fills, in the currency the profit is in
        std::uint32_t fills = 0;
        bool open = false;                      // not closed when the backtest ended

        // The profit less the commissions; nothing if it is out of range.
        [[nodiscard]]
        std::optional<Money<>> net() const noexcept {
            const auto precision = std::max(profit.precision(), commission.precision());
            const auto made = rescale(profit, precision);
            const auto paid = rescale(commission, precision);
            return made && paid ? checked_sub(*made, *paid) : std::nullopt;
        }

        [[nodiscard]]
        std::chrono::milliseconds duration() const noexcept {
            return closed - opened;
        }
    };
}
