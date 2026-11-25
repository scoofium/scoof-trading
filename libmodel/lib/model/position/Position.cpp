#include "model/position/Position.h"

#include <algorithm>
#include <cstddef>
#include <limits>
#include <utility>
#include <variant>

namespace scoof {
    namespace {
        // The coin a position in `instrument` holds: a pair's base currency.
        [[nodiscard]]
        std::optional<Currency> held_of(const Instrument& instrument) noexcept {
            if (const auto* pair = std::get_if<CurrencyPair>(&instrument)) {
                return pair->base_currency();
            }
            return std::nullopt;
        }
    }

    Position Position::of(const Instrument& instrument) noexcept {
        return Position(spec_of(instrument), held_of(instrument));
    }

    std::optional<Position> Position::from(const Instrument& instrument, const PositionSnapshot& snapshot) noexcept {
        return from(spec_of(instrument), snapshot, held_of(instrument));
    }

    std::optional<Position> Position::from(const InstrumentSpec& spec, const PositionSnapshot& snapshot, std::optional<Currency> held) noexcept {
        if (snapshot.instrument_id != spec.id() || snapshot.quantity.precision() != spec.size_precision()) {
            return std::nullopt;
        }
        Position position(spec, std::move(held));
        const bool open = snapshot.side != PositionSide::Flat && snapshot.quantity.raw() != 0;
        if (!open) {
            return position;
        }
        if (!snapshot.entry_price) {
            return std::nullopt;
        }
        // An entry price finer than the instrument's, an average as venues give it, is rounded
        // once to the position's money.
        const auto cost = notional_at(*snapshot.entry_price, snapshot.quantity, position.money_precision());
        const auto quantity = details::with_sign<SignedFixedValue>(snapshot.quantity.raw(), snapshot.side == PositionSide::Short);
        if (!cost || !quantity) {
            return std::nullopt;
        }
        position._quantity = *quantity;
        position._cost = cost->raw();
        // A snapshot does not say when the position was opened, only when it last changed.
        position._ts_last_venue = snapshot.ts_venue;
        position._ts_last_local = snapshot.ts_local;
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
                opened = fill.ts_venue;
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
                opened = fill.ts_venue;
            }
        }

        // A commission in the coin held was taken from what was bought: the position holds less.
        Money dust = _dust;
        if (_held && fill.commission_currency.symbol() == _held->symbol() && fill.commission.raw() != 0) {
            const SignedFixedValue traded = quantity;
            if (!take_held(fill.commission, quantity, cost, dust)) {
                return std::unexpected(PositionError::Overflow);
            }
            if (quantity != 0 && (traded == 0 || (traded > 0) != (quantity > 0))) {
                opened = fill.ts_venue;
            }
        }

        const auto charged = std::ranges::find(_commissions, fill.commission_currency.symbol(), [](const Commission& kept) { return kept.currency.symbol(); });
        const auto commission = charged == _commissions.end() ? std::optional(fill.commission) : checked_add(charged->amount, fill.commission);
        if (!commission) {
            return std::unexpected(PositionError::Overflow);
        }

        _quantity = quantity;
        _cost = cost;
        _realized = realized;
        _dust = dust;
        if (charged == _commissions.end()) {
            _commissions.push_back(Commission{.currency = fill.commission_currency, .amount = *commission});
        } else {
            charged->amount = *commission;
        }
        _ts_opened = opened;
        _ts_last_venue = fill.ts_venue;
        _ts_last_local = fill.ts_local;
        ++_fills;
        return {};
    }

    std::expected<void, PositionError> Position::apply(const FundingPayment& payment) {
        if (payment.instrument_id != _instrument_id) {
            return std::unexpected(PositionError::WrongInstrument);
        }
        const auto funding = checked_add(_funding, payment.amount);
        if (!funding) {
            return std::unexpected(PositionError::Overflow);
        }
        _funding = *funding;
        return {};
    }

    bool Position::take_held(const Money& commission, SignedFixedValue& quantity, SignedFixedValue& cost, Money& dust) const noexcept {
        // What is held, quantity and dust together, in raw units of the finest precision of the
        // size, the dust and the commission; a factor past 10^18 would not fit the signed raw.
        const FixedPrecision precision = std::max({_size_precision, dust.precision(), commission.precision()});
        const std::size_t shift = precision - _size_precision;
        const auto fine_dust = rescale(dust, precision);
        const auto fine_commission = rescale(commission, precision);
        if (shift > std::numeric_limits<SignedFixedValue>::digits10 || !fine_dust || !fine_commission) {
            return false;
        }
        const auto factor = static_cast<SignedFixedValue>(details::POW10_U64[shift]);
        SignedFixedValue held = 0;
        if (!details::checked_mul(quantity, factor, held) || !details::checked_add(held, fine_dust->raw(), held) ||
            !details::checked_sub(held, fine_commission->raw(), held)) {
            return false;
        }

        // What fits the size precision stays the quantity, toward zero, and the rest is dust.
        const SignedFixedValue left = held / factor;
        const FixedValue before = details::magnitude(quantity);
        const FixedValue after = details::magnitude(left);
        SignedFixedValue left_cost = 0;
        if (quantity != 0 && left != 0 && (quantity > 0) == (left > 0)) {
            // The part taken goes at its share of the cost, as a close would take it; a rebate
            // that adds to the side the position is on adds at no cost.
            left_cost = cost;
            if (after < before) {
                const auto basis = details::mul_div_rounded(cost, before - after, before);
                if (!basis || !details::checked_sub(cost, *basis, left_cost)) {
                    return false;
                }
            }
        }
        // Taken to flat, all of the cost goes; past it, or from flat, the other side cost nothing.
        quantity = left;
        cost = left_cost;
        dust = Money(held - left * factor, precision);
        return true;
    }

    std::optional<Money> Position::unrealized_pnl(const Price price) const noexcept {
        if (price.precision() != _price_precision) {
            return std::nullopt;
        }
        const auto value = notional(price, details::magnitude(_quantity));
        SignedFixedValue profit = 0;
        if (!value || !(_quantity >= 0 ? details::checked_sub(*value, _cost, profit) : details::checked_sub(_cost, *value, profit))) {
            return std::nullopt;
        }
        return Money(profit, money_precision());
    }
}
