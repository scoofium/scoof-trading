#pragma once

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include "decimal/FixedValue.h"
#include "domain/Currency.h"
#include "domain/InstrumentId.h"
#include "domain/Money.h"
#include "domain/Price.h"
#include "domain/Quantity.h"
#include "instrument/InstrumentSpec.h"
#include "order/OrderEvents.h"
#include "order/OrderSide.h"
#include "position/PositionSide.h"
#include "position/PositionSnapshot.h"

namespace scoof {
    // Why a Position refused a fill; it is left as it was.
    enum class PositionError: std::uint8_t {
        WrongInstrument, // the fill is of another instrument
        InvalidFill,     // a fill of nothing, or at other precisions than the position's
        Overflow,        // the position, its cost or its profit does not fit
    };

    // What a position has paid a venue in one currency; below zero for net rebates.
    struct Commission final {
        Currency currency;
        Money<> amount;

        friend constexpr bool operator==(const Commission&, const Commission&) noexcept = default;
    };

    // The net position in an instrument, as the fills applied to it make it: one side at a time,
    // as on a venue in one-way mode, where a sell reduces a long before it opens a short.
    // Apply each fill once; a Position does not tell repeats apart, as an Order does.
    //
    // Money is in the quote currency, at the sum of the price and size precisions, so that the
    // cost of what opens a position is exact. Closing part of a position takes that share of
    // its cost, rounded half away from zero; closing it all takes what is left, so the rounding
    // never adds up. Profit is (exit - entry) * quantity, which is what spot and linear contracts
    // make; inverse contracts settle in the base currency, which this does not work out.
    // Commissions are kept apart, per currency, as venues charge some in the base currency.
    class Position final {
    public:
        Position(const InstrumentId& instrument_id, const FixedPrecision price_precision, const FixedPrecision size_precision) noexcept:
            _instrument_id(instrument_id),
            _price_precision(price_precision),
            _size_precision(size_precision) {}

        explicit Position(const InstrumentSpec& spec) noexcept:
            Position(spec.id(), spec.price_precision(), spec.size_precision()) {}

        // The position `snapshot` reports, as if one fill had opened it at the venue's entry
        // price, which may be finer than the instrument's: its cost is rounded half away from
        // zero. Profits start at zero. Nothing for a snapshot of another instrument, at another
        // size precision, open without an entry price, or too large to hold.
        [[nodiscard]]
        static std::optional<Position> from(const InstrumentSpec& spec, const PositionSnapshot& snapshot) noexcept {
            if (snapshot.instrument_id != spec.id() || snapshot.quantity.precision() != spec.size_precision()) {
                return std::nullopt;
            }
            Position position(spec);
            const bool open = snapshot.side != PositionSide::Flat && snapshot.quantity.raw() != 0;
            if (!open) {
                return position;
            }
            if (!snapshot.entry_price) {
                return std::nullopt;
            }
            const auto value = checked_mul(*snapshot.entry_price, snapshot.quantity);
            const auto cost = value ? rescale(*value, position.money_precision()) : std::nullopt;
            const auto quantity = details::with_sign<SignedFixedValue>(snapshot.quantity.raw(), snapshot.side == PositionSide::Short);
            if (!cost || !quantity) {
                return std::nullopt;
            }
            position._quantity = *quantity;
            position._cost = cost->raw();
            position._ts_opened = snapshot.ts_event;
            position._ts_last = snapshot.ts_event;
            return position;
        }

        // Whether `snapshot` has this position's side and size: what a venue and a Position
        // kept from its fills must agree on, whatever their prices and profits.
        [[nodiscard]]
        bool matches(const PositionSnapshot& snapshot) const noexcept {
            const bool flat = snapshot.side == PositionSide::Flat || snapshot.quantity.raw() == 0;
            if (flat || !is_open()) {
                return flat && !is_open();
            }
            return snapshot.side == side() && snapshot.quantity == quantity();
        }

        // Opens, adds to, reduces, closes or reverses the position by `fill`, or refuses it.
        std::expected<void, PositionError> apply(const OrderFilled& fill) {
            if (fill.instrument_id != _instrument_id) {
                return std::unexpected(PositionError::WrongInstrument);
            }
            if (fill.last_quantity.raw() == 0 || fill.last_quantity.precision() != _size_precision || fill.last_price.precision() != _price_precision) {
                return std::unexpected(PositionError::InvalidFill);
            }

            // Worked out on copies, and kept only if all of it fits.
            const bool buy = fill.side == OrderSide::Buy;
            const FixedValue size = fill.last_quantity.raw();
            const FixedValue open = details::magnitude(_quantity);
            SignedFixedValue quantity = _quantity;
            SignedFixedValue cost = _cost;
            SignedFixedValue realized = _realized;
            auto opened = _ts_opened;

            if (_quantity == 0 || (_quantity > 0) == buy) {
                // Opens, or adds to the side it is on.
                const auto value = notional(fill.last_price, size);
                const auto signed_size = details::with_sign<SignedFixedValue>(size, !buy);
                if (!value || !signed_size || !details::checked_add(cost, *value, cost) || !details::checked_add(quantity, *signed_size, quantity)) {
                    return std::unexpected(PositionError::Overflow);
                }
                if (_quantity == 0) {
                    opened = fill.ts_event;
                }
            } else {
                // Reduces, then opens the other way with what is left of the fill.
                const FixedValue closed = std::min(size, open);
                const auto basis = closed == open ? std::optional(cost) : details::mul_div_rounded(cost, closed, open);
                const auto proceeds = notional(fill.last_price, closed);
                if (!basis || !proceeds) {
                    return std::unexpected(PositionError::Overflow);
                }
                SignedFixedValue profit = 0;
                const bool fits = _quantity > 0 ? details::checked_sub(*proceeds, *basis, profit) : details::checked_sub(*basis, *proceeds, profit);
                if (!fits || !details::checked_add(realized, profit, realized) || !details::checked_sub(cost, *basis, cost)) {
                    return std::unexpected(PositionError::Overflow);
                }
                const auto signed_closed = details::with_sign<SignedFixedValue>(closed, _quantity < 0);
                quantity = _quantity - *signed_closed; // toward zero, so it fits

                if (const FixedValue rest = size - closed; rest != 0) {
                    const auto value = notional(fill.last_price, rest);
                    const auto signed_rest = details::with_sign<SignedFixedValue>(rest, !buy);
                    if (!value || !signed_rest) {
                        return std::unexpected(PositionError::Overflow);
                    }
                    cost = *value;
                    quantity = *signed_rest;
                    opened = fill.ts_event;
                }
            }

            auto commissions = _commissions;
            if (!add_commission(commissions, fill)) {
                return std::unexpected(PositionError::Overflow);
            }

            _quantity = quantity;
            _cost = cost;
            _realized = realized;
            _commissions = std::move(commissions);
            _ts_opened = opened;
            _ts_last = fill.ts_event;
            ++_fills;
            return {};
        }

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

        // The size of the position, whichever side it is on.
        [[nodiscard]]
        Quantity<> quantity() const noexcept {
            return Quantity<>(details::magnitude(_quantity), _size_precision);
        }

        // What the open quantity cost: what it was bought for if long, sold for if short.
        [[nodiscard]]
        Money<> cost_basis() const noexcept {
            return Money<>(_cost, money_precision());
        }

        // The average price the open quantity was entered at, at `precision`, rounded half away
        // from zero; nothing when flat.
        [[nodiscard]]
        std::optional<Price<>> average_open_price(const FixedPrecision precision) const noexcept {
            return average_price(cost_basis(), quantity(), precision);
        }

        // At the instrument's price precision.
        [[nodiscard]]
        std::optional<Price<>> average_open_price() const noexcept {
            return average_open_price(_price_precision);
        }

        // The profit made on what has closed, before commissions.
        [[nodiscard]]
        Money<> realized_pnl() const noexcept {
            return Money<>(_realized, money_precision());
        }

        // The profit the open quantity would make closed at `price`, before commissions: zero
        // when flat. Nothing for a price at another precision, or a result out of range.
        [[nodiscard]]
        std::optional<Money<>> unrealized_pnl(const Price<> price) const noexcept {
            if (price.precision() != _price_precision) {
                return std::nullopt;
            }
            const auto value = notional(price, details::magnitude(_quantity));
            SignedFixedValue profit = 0;
            if (!value || !(_quantity >= 0 ? details::checked_sub(*value, _cost, profit) : details::checked_sub(_cost, *value, profit))) {
                return std::nullopt;
            }
            return Money<>(profit, money_precision());
        }

        // Commissions paid, per currency, in the order first charged.
        [[nodiscard]]
        std::span<const Commission> commissions() const noexcept {
            return _commissions;
        }

        // Fills applied so far.
        [[nodiscard]]
        std::uint64_t fill_count() const noexcept {
            return _fills;
        }

        // When the position last opened from flat, or reversed; 0 before any fill.
        [[nodiscard]]
        std::chrono::milliseconds ts_opened() const noexcept {
            return _ts_opened;
        }

        // When the last fill applied happened.
        [[nodiscard]]
        std::chrono::milliseconds ts_last() const noexcept {
            return _ts_last;
        }

    private:
        [[nodiscard]]
        FixedPrecision money_precision() const noexcept {
            return static_cast<FixedPrecision>(_price_precision + _size_precision);
        }

        // `price` times `size` raw units, as a raw Money at the sum of the precisions.
        [[nodiscard]]
        std::optional<SignedFixedValue> notional(const Price<> price, const FixedValue size) const noexcept {
            const auto value = checked_mul(price, Quantity<>(size, _size_precision));
            return value ? std::optional(value->raw()) : std::nullopt;
        }

        // Adds the fill's commission to its currency's, at the finer of the two precisions.
        static bool add_commission(std::vector<Commission>& commissions, const OrderFilled& fill) {
            const auto same = std::ranges::find_if(commissions, [&](const Commission& kept) { return kept.currency.symbol() == fill.commission_currency.symbol(); });
            if (same == commissions.end()) {
                commissions.push_back(Commission{.currency = fill.commission_currency, .amount = fill.commission});
                return true;
            }
            const FixedPrecision precision = std::max(same->amount.precision(), fill.commission.precision());
            const auto kept = rescale(same->amount, precision);
            const auto added = rescale(fill.commission, precision);
            const auto sum = kept && added ? checked_add(*kept, *added) : std::nullopt;
            if (!sum) {
                return false;
            }
            same->amount = *sum;
            return true;
        }

        InstrumentId _instrument_id;
        FixedPrecision _price_precision;
        FixedPrecision _size_precision;
        SignedFixedValue _quantity = 0; // above zero long, below short
        SignedFixedValue _cost = 0;     // of the open quantity, at the sum of the precisions
        SignedFixedValue _realized = 0; // likewise
        std::vector<Commission> _commissions;
        std::chrono::milliseconds _ts_opened{};
        std::chrono::milliseconds _ts_last{};
        std::uint64_t _fills = 0;
    };
}
