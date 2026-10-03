#pragma once

#include <chrono>

#include "Message.h"
#include "domain/Price.h"
#include "domain/Quantity.h"

namespace scoof {
    class QuoteTick final: public Message {
    public:
        explicit constexpr QuoteTick(FixedPrecision price_precision, FixedPrecision quantity_precision, SignedFixedValue bid_price, SignedFixedValue ask_price, FixedValue bid_size, FixedValue ask_size, std::chrono::milliseconds ts_event, std::chrono::milliseconds ts_init) noexcept:
            Message(ts_event, ts_init),
            _price_precision(price_precision),
            _quantity_precision(quantity_precision),
            _bid_price(bid_price),
            _ask_price(ask_price),
            _bid_size(bid_size),
            _ask_size(ask_size){}

        [[nodiscard]]
        Price<> bid() const noexcept {
            return Price<>(_bid_price, _price_precision);
        }

        [[nodiscard]]
        Price<> ask() const noexcept {
            return Price<>(_ask_price, _price_precision);
        }

        [[nodiscard]]
        Quantity<> bid_size() const noexcept {
            return Quantity<>(_bid_size, _quantity_precision);
        }

        [[nodiscard]]
        Quantity<> ask_size() const noexcept {
            return Quantity<>(_ask_size, _quantity_precision);
        }

    private:
        FixedPrecision _price_precision;
        FixedPrecision _quantity_precision;
        SignedFixedValue _bid_price;
        SignedFixedValue _ask_price;
        FixedValue _bid_size;
        FixedValue _ask_size;
    };
}
