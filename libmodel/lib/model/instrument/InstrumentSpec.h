#pragma once

#include <optional>

#include "model/domain/InstrumentId.h"
#include "model/domain/Money.h"
#include "model/domain/Price.h"
#include "model/domain/Quantity.h"
#include "tools/decimal/DynamicPrecision.h"
#include "tools/decimal/Fixed.h"
#include "tools/decimal/FixedValue.h"

namespace scoof {
    namespace details {
        // `value` at `precision`, exactly: nothing when that would round it, or overflow.
        template<FixedRep Raw, typename Tag>
        [[nodiscard]]
        constexpr std::optional<Fixed<DYNAMIC_PRECISION, Raw, Tag>> rescale_exactly(const Fixed<DYNAMIC_PRECISION, Raw, Tag> value, const FixedPrecision precision) noexcept {
            const auto scaled = rescale(value, precision);
            if (!scaled || precision >= value.precision()) {
                return scaled; // finer is exact, or did not fit
            }
            // Coarser rounds: exact only if scaling back gives the value again.
            const auto back = rescale(*scaled, value.precision());
            return back && back->raw() == value.raw() ? scaled : std::nullopt;
        }

        // Whether `a` and `b` are both nothing, or both identical values.
        template<FixedRep Raw, typename Tag>
        [[nodiscard]]
        constexpr bool identical(const std::optional<Fixed<DYNAMIC_PRECISION, Raw, Tag>> a, const std::optional<Fixed<DYNAMIC_PRECISION, Raw, Tag>> b) noexcept {
            return a && b ? scoof::identical(*a, *b) : a.has_value() == b.has_value();
        }
    }

    // What every instrument has: its id, the steps its prices and order sizes move in, and the
    // limits on an order. The precisions of its prices and sizes are those of the steps.
    //
    // The limits keep the precision the venue gave them, which may be finer than the size
    // step's: Bybit gives a spot maximum of 71.73956243 with a step of 0.000001. A market
    // order may have a lower maximum of its own, as Bybit's and OKX's have: Bybit takes 1500 BTC
    // of BTCUSDT on a limit order, but 150 on a market one.
    class InstrumentSpec final {
    public:
        // Nothing unless both steps are above zero, and the minimum quantity is at most each
        // maximum there is.
        [[nodiscard]]
        static constexpr std::optional<InstrumentSpec> from(const InstrumentId& id, const Price<> price_increment, const Quantity<> size_increment, const Quantity<> min_quantity, const std::optional<Quantity<>> max_quantity = std::nullopt, const std::optional<Money<>> min_notional = std::nullopt,
                                                            const std::optional<Quantity<>> max_market_quantity = std::nullopt) noexcept {
            if (price_increment.raw() <= 0 || size_increment.raw() == 0) {
                return std::nullopt;
            }
            if (max_quantity && min_quantity > *max_quantity) {
                return std::nullopt;
            }
            if (max_market_quantity && min_quantity > *max_market_quantity) {
                return std::nullopt;
            }
            return InstrumentSpec(id, price_increment, size_increment, min_quantity, max_quantity, min_notional, max_market_quantity);
        }

        [[nodiscard]]
        constexpr const InstrumentId& id() const noexcept {
            return _id;
        }

        // The tick size: every price is a multiple of it.
        [[nodiscard]]
        constexpr Price<> price_increment() const noexcept {
            return _price_increment;
        }

        // The lot size: every order size is a multiple of it.
        [[nodiscard]]
        constexpr Quantity<> size_increment() const noexcept {
            return _size_increment;
        }

        [[nodiscard]]
        constexpr FixedPrecision price_precision() const noexcept {
            return _price_increment.precision();
        }

        [[nodiscard]]
        constexpr FixedPrecision size_precision() const noexcept {
            return _size_increment.precision();
        }

        [[nodiscard]]
        constexpr Quantity<> min_quantity() const noexcept {
            return _min_quantity;
        }

        // Nothing when the venue sets no maximum.
        [[nodiscard]]
        constexpr std::optional<Quantity<>> max_quantity() const noexcept {
            return _max_quantity;
        }

        // The most of a market order, a stop-market one's too once it triggers, when the venue
        // sets one of its own, lower than max_quantity(); nothing when it sets none.
        [[nodiscard]]
        constexpr std::optional<Quantity<>> max_market_quantity() const noexcept {
            return _max_market_quantity;
        }

        // The least value of an order, in the currency it is quoted in; nothing when the venue
        // sets none.
        [[nodiscard]]
        constexpr std::optional<Money<>> min_notional() const noexcept {
            return _min_notional;
        }

        // `price` at this instrument's price precision, as QuoteTick and TradeTick hold it;
        // nothing when that would round it, i.e. it is finer than the tick allows, or overflow.
        // It need not be a multiple of the tick.
        [[nodiscard]]
        constexpr std::optional<Price<>> make_price(const Price<> price) const noexcept {
            return details::rescale_exactly(price, price_precision());
        }

        // `size` at this instrument's size precision; as make_price().
        [[nodiscard]]
        constexpr std::optional<Quantity<>> make_quantity(const Quantity<> size) const noexcept {
            return details::rescale_exactly(size, size_precision());
        }

        // Identical, not only equal in value: the steps' precisions are the instrument's, and the
        // limits keep the venue's, so an instrument listed again at another precision is another.
        friend constexpr bool operator==(const InstrumentSpec& a, const InstrumentSpec& b) noexcept {
            return a._id == b._id && identical(a._price_increment, b._price_increment) && identical(a._size_increment, b._size_increment) && identical(a._min_quantity, b._min_quantity)
                && details::identical(a._max_quantity, b._max_quantity) && details::identical(a._min_notional, b._min_notional) && details::identical(a._max_market_quantity, b._max_market_quantity);
        }

    private:
        constexpr InstrumentSpec(const InstrumentId& id, const Price<> price_increment, const Quantity<> size_increment, const Quantity<> min_quantity, const std::optional<Quantity<>> max_quantity, const std::optional<Money<>> min_notional,
                                 const std::optional<Quantity<>> max_market_quantity) noexcept:
            _id(id),
            _price_increment(price_increment),
            _size_increment(size_increment),
            _min_quantity(min_quantity),
            _max_quantity(max_quantity),
            _max_market_quantity(max_market_quantity),
            _min_notional(min_notional) {}

        InstrumentId _id;
        Price<> _price_increment;
        Quantity<> _size_increment;
        Quantity<> _min_quantity;
        std::optional<Quantity<>> _max_quantity;
        std::optional<Quantity<>> _max_market_quantity;
        std::optional<Money<>> _min_notional;
    };
}
