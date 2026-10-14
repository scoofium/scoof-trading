#include "model/position/Position.h"

namespace scoof {
    std::optional<Position> Position::from(const InstrumentSpec& spec, const PositionSnapshot& snapshot) noexcept {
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

    bool Position::matches(const PositionSnapshot& snapshot) const noexcept {
        const bool flat = snapshot.side == PositionSide::Flat || snapshot.quantity.raw() == 0;
        if (flat || !is_open()) {
            return flat && !is_open();
        }
        return snapshot.side == side() && snapshot.quantity == quantity();
    }

    std::expected<void, PositionError> Position::apply(const OrderFilled& fill) {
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

        const auto charged = std::ranges::find(_commissions, fill.commission_currency.symbol(), [](const Commission& kept) { return kept.currency.symbol(); });
        const auto commission = charged == _commissions.end() ? std::optional(fill.commission) : checked_add_finer(charged->amount, fill.commission);
        if (!commission) {
            return std::unexpected(PositionError::Overflow);
        }

        _quantity = quantity;
        _cost = cost;
        _realized = realized;
        if (charged == _commissions.end()) {
            _commissions.push_back(Commission{.currency = fill.commission_currency, .amount = *commission});
        } else {
            charged->amount = *commission;
        }
        _ts_opened = opened;
        _ts_last = fill.ts_event;
        ++_fills;
        return {};
    }

    std::expected<void, PositionError> Position::apply(const FundingPayment& payment) {
        if (payment.instrument_id != _instrument_id) {
            return std::unexpected(PositionError::WrongInstrument);
        }
        const auto funding = checked_add_finer(_funding, payment.amount);
        if (!funding) {
            return std::unexpected(PositionError::Overflow);
        }
        _funding = *funding;
        return {};
    }

    std::optional<Money<>> Position::unrealized_pnl(const Price<> price) const noexcept {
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
}
