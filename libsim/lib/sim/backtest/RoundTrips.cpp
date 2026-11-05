#include "sim/backtest/RoundTrips.h"

#include <algorithm>
#include <cstddef>
#include <unordered_map>

#include "model/domain/InstrumentId.h"
#include "model/domain/Money.h"
#include "model/domain/Quantity.h"
#include "model/order/OrderSide.h"
#include "model/position/Position.h"
#include "model/position/PositionSide.h"
#include "tools/decimal/FixedValue.h"

namespace scoof::sim {
    namespace {
        // A value as a double, for the averages, which are for reading.
        template<typename F>
        double number(const F value) noexcept {
            double out = static_cast<double>(value.raw());
            for (auto digits = value.precision(); digits > 0; --digits) {
                out /= 10.0;
            }
            return out;
        }

        // An instrument's position, and the trip it is on, if any.
        struct Kept final {
            Position position;
            std::size_t trip = 0;      // its place among the trips, while `on`
            bool on = false;
            double entered_value = 0.0; // price times size of what entered it
            double entered_size = 0.0;
            double left_value = 0.0;    // and of what left it
            double left_size = 0.0;
        };

        // `amount`, a share `part` of `whole` of it: what of a fill's commission goes with
        // that much of the fill.
        Money<> share(const Money<> amount, const FixedValue part, const FixedValue whole) noexcept {
            if (whole == 0 || part >= whole) {
                return amount;
            }
            const double shared = static_cast<double>(amount.raw()) * (static_cast<double>(part) / static_cast<double>(whole));
            return Money<>(static_cast<SignedFixedValue>(shared), amount.precision());
        }

        // `total` plus `amount`, at the precision of `total`; `total` if it does not fit.
        Money<> plus(const Money<> total, const Money<> amount) noexcept {
            const auto scaled = rescale(amount, total.precision());
            const auto sum = scaled ? checked_add(total, *scaled) : std::nullopt;
            return sum.value_or(total);
        }
    }

    std::vector<RoundTrip> round_trips(const std::span<const OrderFilled> fills, const Instruments& instruments) {
        std::vector<RoundTrip> trips;
        std::unordered_map<InstrumentId, Kept> kept;

        for (const OrderFilled& fill: fills) {
            auto it = kept.find(fill.instrument_id);
            if (it == kept.end()) {
                const Instrument* instrument = instruments.find(fill.instrument_id);
                if (instrument == nullptr) {
                    continue;
                }
                it = kept.emplace(fill.instrument_id, Kept{.position = Position::of(*instrument)}).first;
            }
            Kept& state = it->second;

            const PositionSide side_before = state.position.side();
            const FixedValue held_before = state.position.is_open() ? state.position.quantity().raw() : 0;
            const Money<> realized_before = state.position.realized_pnl();
            if (!state.position.apply(fill)) {
                continue;
            }
            const FixedValue size = fill.last_quantity.raw();
            const bool buys = fill.side == OrderSide::Buy;
            const bool reduces = held_before != 0 && (side_before == PositionSide::Long) != buys;
            // What of the fill closes the position held, and what opens or adds to one.
            const FixedValue closing = reduces ? std::min(size, held_before) : 0;
            const FixedValue opening = size - closing;
            const double price = number(fill.last_price);

            if (closing != 0 && state.on) {
                RoundTrip& trip = trips[state.trip];
                const auto made = checked_sub(state.position.realized_pnl(), realized_before);
                if (made) {
                    trip.profit = plus(trip.profit, *made);
                }
                trip.commission = plus(trip.commission, share(fill.commission, closing, size));
                trip.closed = fill.ts_venue.since_epoch();
                ++trip.fills;
                const double closed_size = number(Quantity<>(closing, fill.last_quantity.precision()));
                state.left_value += price * closed_size;
                state.left_size += closed_size;
                trip.exit_price = state.left_value / state.left_size;
                if (closing == held_before) {
                    trip.open = false;
                    state.on = false;
                }
            }
            if (opening != 0) {
                if (!state.on) {
                    state.on = true;
                    state.trip = trips.size();
                    state.entered_value = state.entered_size = state.left_value = state.left_size = 0.0;
                    trips.push_back(RoundTrip{.instrument = fill.instrument_id,
                                              .side = buys ? PositionSide::Long : PositionSide::Short,
                                              .quantity = Quantity<>(0, fill.last_quantity.precision()),
                                              .opened = fill.ts_venue.since_epoch(),
                                              .closed = fill.ts_venue.since_epoch(),
                                              .profit = Money<>(0, realized_before.precision()),
                                              .commission = Money<>(0, fill.commission.precision()),
                                              .open = true});
                }
                RoundTrip& trip = trips[state.trip];
                // A fill that reversed counted once already, with the trip it closed.
                trip.commission = plus(trip.commission, closing != 0 ? Money<>(fill.commission.raw() - share(fill.commission, closing, size).raw(), fill.commission.precision())
                                                                    : fill.commission);
                trip.closed = fill.ts_venue.since_epoch();
                ++trip.fills;
                const double opened_size = number(Quantity<>(opening, fill.last_quantity.precision()));
                state.entered_value += price * opened_size;
                state.entered_size += opened_size;
                trip.entry_price = state.entered_value / state.entered_size;
                trip.quantity = std::max(trip.quantity, state.position.quantity());
            }
        }
        return trips;
    }
}
