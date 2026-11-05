#pragma once

#include <cassert>
#include <chrono>
#include <cstddef>
#include <optional>

#include "model/bar/Bar.h"
#include "model/bar/BarType.h"
#include "model/domain/Price.h"
#include "model/domain/Quantity.h"
#include "model/domain/Timestamp.h"
#include "tools/decimal/FixedValue.h"

namespace scoof {
    // Accumulates updates, a price and a size each, into the bar being built: the first price
    // opens it, the highest and lowest bound it, the last closes it, and the sizes add up to
    // its volume. build() hands the bar out and starts the next.
    class BarBuilder final {
    public:
        BarBuilder(const BarType& bar_type, const FixedPrecision price_precision, const FixedPrecision size_precision) noexcept:
            _bar_type(bar_type),
            _price_precision(price_precision),
            _size_precision(size_precision) {}

        // The prices and sizes must be at the precisions the builder was made with.
        void update(const Price<> price, const Quantity<> size) noexcept {
            assert(price.precision() == _price_precision && size.precision() == _size_precision && "an update at other precisions");
            const SignedFixedValue raw = price.raw();
            if (_count == 0) {
                _open = _high = _low = raw;
            } else {
                _high = raw > _high ? raw : _high;
                _low = raw < _low ? raw : _low;
            }
            _close = raw;
            _volume = (Quantity<>(_volume, _size_precision) + size).raw();
            ++_count;
        }

        // The bar of the updates since the last one, which then starts the next. Without any
        // since, a flat bar at the last close and of no volume, as a span without trading has;
        // nothing if there has never been an update to take a close from.
        [[nodiscard]]
        std::optional<Bar> build(const VenueTime ts_venue, const LocalTime ts_local) noexcept {
            if (_count == 0) {
                if (!_last_close) {
                    return std::nullopt;
                }
                _open = _high = _low = _close = *_last_close;
            }

            const auto bar = Bar::from(_bar_type, price(_open), price(_high), price(_low), price(_close), volume(), ts_venue, ts_local);
            assert(bar.has_value() && "the builder's prices are consistent by construction");
            _last_close = _close;
            _count = 0;
            _volume = 0;
            return bar;
        }

        // Forgets everything, the last close too.
        void reset() noexcept {
            _count = 0;
            _volume = 0;
            _last_close.reset();
        }

        [[nodiscard]]
        const BarType& bar_type() const noexcept {
            return _bar_type;
        }

        // Updates since the last bar.
        [[nodiscard]]
        std::size_t count() const noexcept {
            return _count;
        }

        // Volume since the last bar.
        [[nodiscard]]
        Quantity<> volume() const noexcept {
            return Quantity<>(_volume, _size_precision);
        }

        [[nodiscard]]
        FixedPrecision price_precision() const noexcept {
            return _price_precision;
        }

        [[nodiscard]]
        FixedPrecision size_precision() const noexcept {
            return _size_precision;
        }

    private:
        [[nodiscard]]
        Price<> price(const SignedFixedValue raw) const noexcept {
            return Price<>(raw, _price_precision);
        }

        BarType _bar_type;
        FixedPrecision _price_precision;
        FixedPrecision _size_precision;
        std::size_t _count{0};
        SignedFixedValue _open{0};
        SignedFixedValue _high{0};
        SignedFixedValue _low{0};
        SignedFixedValue _close{0};
        FixedValue _volume{0};
        std::optional<SignedFixedValue> _last_close;
    };
}
