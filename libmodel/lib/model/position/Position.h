#pragma once

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include "model/domain/Currency.h"
#include "model/domain/InstrumentId.h"
#include "model/domain/Money.h"
#include "model/domain/Price.h"
#include "model/domain/Quantity.h"
#include "model/domain/Timestamp.h"
#include "model/funding/FundingPayment.h"
#include "model/instrument/Instrument.h"
#include "model/instrument/InstrumentSpec.h"
#include "model/order/OrderSide.h"
#include "model/order/event/OrderFilled.h"
#include "model/position/Commission.h"
#include "model/position/PositionError.h"
#include "model/position/PositionSide.h"
#include "model/position/PositionSnapshot.h"
#include "tools/decimal/FixedValue.h"

namespace scoof {
    // The net position in an instrument, as the fills applied to it make it: one side at a time,
    // as on a venue in one-way mode, where a sell reduces a long before it opens a short.
    // Apply each fill once; a Position does not tell repeats apart, as an Order does.
    //
    // Money is in the quote currency, at the sum of the price and size precisions, so that the
    // cost of what opens a position is exact. Closing part of a position takes that share of
    // its cost, rounded half away from zero; closing it all takes what is left, so the rounding
    // never adds up. Profit is (exit - entry) * quantity, which is what spot and linear contracts
    // make, the only kinds the model has.
    // Commissions are kept apart, per currency, as venues charge some in the base currency, and
    // so is funding, which is neither profit from trading nor a charge for it.
    //
    // A position may hold a coin, as a pair's does its base currency: a commission charged in
    // that coin is taken from what was bought, so it comes out of the quantity too, and that
    // part's share of the cost goes with it, at no profit, as the commission already counts it.
    // What it leaves finer than the size precision is kept as dust(), which no order can trade.
    class Position final {
    public:
        Position(const InstrumentId& instrument_id, const FixedPrecision price_precision, const FixedPrecision size_precision,
                 std::optional<Currency> held = std::nullopt) noexcept:
            _instrument_id(instrument_id),
            _price_precision(price_precision),
            _size_precision(size_precision),
            _held(std::move(held)) {}

        explicit Position(const InstrumentSpec& spec, std::optional<Currency> held = std::nullopt) noexcept:
            Position(spec.id(), spec.price_precision(), spec.size_precision(), std::move(held)) {}

        // A position in `instrument`, holding the base currency of a pair, and no coin of a
        // contract, whose commissions are only charges.
        [[nodiscard]]
        static Position of(const Instrument& instrument) noexcept;

        // The position `snapshot` reports, as if one fill had opened it at the venue's entry
        // price, which may be finer than the instrument's: its cost is rounded half away from
        // zero. Profits start at zero, and so does the dust. Nothing for a snapshot of another
        // instrument, at another size precision, open without an entry price, or too large to hold.
        [[nodiscard]]
        static std::optional<Position> from(const InstrumentSpec& spec, const PositionSnapshot& snapshot, std::optional<Currency> held = std::nullopt) noexcept;

        // As above, holding what of() would.
        [[nodiscard]]
        static std::optional<Position> from(const Instrument& instrument, const PositionSnapshot& snapshot) noexcept;

        // Whether `snapshot` has this position's side and size: what a venue and a Position
        // kept from its fills must agree on, whatever their prices and profits.
        [[nodiscard]]
        bool matches(const PositionSnapshot& snapshot) const noexcept;

        // Opens, adds to, reduces, closes or reverses the position by `fill`, or refuses it.
        [[nodiscard]]
        std::expected<void, PositionError> apply(const OrderFilled& fill);

        // Adds `payment` to the funding the position has had; it moves nothing else.
        [[nodiscard]]
        std::expected<void, PositionError> apply(const FundingPayment& payment);

        [[nodiscard]]
        const InstrumentId& instrument_id() const noexcept {
            return _instrument_id;
        }

        [[nodiscard]]
        PositionSide side() const noexcept {
            return _quantity > 0 ? PositionSide::Long : _quantity < 0 ? PositionSide::Short : PositionSide::Flat;
        }

        [[nodiscard]]
        bool is_open() const noexcept {
            return _quantity != 0;
        }

        // Whether an order on `side` trades against the position, toward flat: a sell of a long
        // one, a buy of a short one. False when flat.
        [[nodiscard]]
        bool reduced_by(const OrderSide side) const noexcept {
            return is_open() && (side == OrderSide::Buy) == (_quantity < 0);
        }

        // The size of the position, whichever side it is on.
        [[nodiscard]]
        Quantity quantity() const noexcept {
            return Quantity(details::magnitude(_quantity), _size_precision);
        }

        // What the open quantity cost: what it was bought for if long, sold for if short.
        [[nodiscard]]
        Money cost_basis() const noexcept {
            return Money(_cost, money_precision());
        }

        // The average price the open quantity was entered at, at `precision`, rounded half away
        // from zero; nothing when flat.
        [[nodiscard]]
        std::optional<Price> average_open_price(const FixedPrecision precision) const noexcept {
            return average_price(cost_basis(), quantity(), precision);
        }

        // At the instrument's price precision.
        [[nodiscard]]
        std::optional<Price> average_open_price() const noexcept {
            return average_open_price(_price_precision);
        }

        // The profit made on what has closed, before commissions.
        [[nodiscard]]
        Money realized_pnl() const noexcept {
            return Money(_realized, money_precision());
        }

        // The profit the open quantity would make closed at `price`, before commissions: zero
        // when flat. Nothing for a price at another precision, or a result out of range.
        [[nodiscard]]
        std::optional<Money> unrealized_pnl(const Price price) const noexcept;

        // The coin the quantity is of, whose commissions come out of it; nothing for a contract.
        [[nodiscard]]
        const std::optional<Currency>& held() const noexcept {
            return _held;
        }

        // What the commissions taken from the quantity left of the coin held, finer than the
        // size precision: on the side of the position, or the one it was on, and at the
        // finest precision of those commissions. Zero before any, and of a contract always.
        [[nodiscard]]
        Money dust() const noexcept {
            return _dust;
        }

        // Commissions paid, per currency, in the order first charged.
        [[nodiscard]]
        std::span<const Commission> commissions() const noexcept {
            return _commissions;
        }

        // The funding received, net: below zero when more was paid. In the instrument's
        // settlement currency, at the finest precision of the payments; zero before any.
        [[nodiscard]]
        Money funding() const noexcept {
            return _funding;
        }

        // Fills applied so far.
        [[nodiscard]]
        std::uint64_t fill_count() const noexcept {
            return _fills;
        }

        // When the position last opened from flat, or reversed. Nothing before any fill, and for
        // a position seeded from a snapshot, until a fill opens it again: the venue does not say.
        [[nodiscard]]
        std::optional<VenueTime> ts_opened() const noexcept {
            return _ts_opened;
        }

        // When the last fill applied happened by the venue's clock; before any, when the
        // snapshot it was seeded from says it last changed, if it says. Nothing otherwise.
        [[nodiscard]]
        std::optional<VenueTime> ts_last_venue() const noexcept {
            return _ts_last_venue;
        }

        // When the last fill applied was made here; before any, when the snapshot it was
        // seeded from was. Nothing before either.
        [[nodiscard]]
        std::optional<LocalTime> ts_last_local() const noexcept {
            return _ts_last_local;
        }

    private:
        [[nodiscard]]
        FixedPrecision money_precision() const noexcept {
            return static_cast<FixedPrecision>(_price_precision + _size_precision);
        }

        // `price` times `size` raw units, as a raw Money at the sum of the precisions.
        [[nodiscard]]
        std::optional<SignedFixedValue> notional(const Price price, const FixedValue size) const noexcept {
            const auto value = checked_mul(price, Quantity(size, _size_precision));
            return value ? std::optional(value->raw()) : std::nullopt;
        }

        // Takes `commission`, in the coin held, out of `quantity` and `dust`, and that part's
        // share of `cost`; false, changing nothing, if it does not fit.
        [[nodiscard]]
        bool take_held(const Money& commission, SignedFixedValue& quantity, SignedFixedValue& cost, Money& dust) const noexcept;

        InstrumentId _instrument_id;
        FixedPrecision _price_precision;
        FixedPrecision _size_precision;
        std::optional<Currency> _held;
        Money _dust = Money(0, 0);
        SignedFixedValue _quantity = 0; // above zero long, below short
        SignedFixedValue _cost = 0;     // of the open quantity, at the sum of the precisions
        SignedFixedValue _realized = 0; // likewise
        std::vector<Commission> _commissions;
        Money _funding = Money(0, 0);
        std::optional<VenueTime> _ts_opened{};
        std::optional<VenueTime> _ts_last_venue{};
        std::optional<LocalTime> _ts_last_local{};
        std::uint64_t _fills = 0;
    };
}
