#pragma once

#include "Message.h"
#include "decimal/Fixed.h"

namespace scoof {
    class QuoteTick final: public Message {
    public:
        explicit constexpr QuoteTick(FixedPrecision price_precision, FixedPrecision quantity_precision, FixedRaw bid_price, FixedRaw ask_price, FixedRaw bid_size, FixedRaw ask_size, std::chrono::milliseconds ts_event, std::chrono::milliseconds ts_init) noexcept:
            Message(ts_event, ts_init),
            _price_precision(price_precision),
            _quantity_precision(quantity_precision),
            _bid_price(bid_price),
            _ask_price(ask_price),
            _bid_size(bid_size),
            _ask_size(ask_size){}

        [[nodiscard]]
        Fixed bid() const noexcept {
            return {_bid_price, _price_precision};
        }

        [[nodiscard]]
        Fixed ask() const noexcept {
            return {_ask_price, _price_precision};
        }

        [[nodiscard]]
        Fixed bid_size() const noexcept {
            return {_bid_size, _quantity_precision}
        }

        [[nodiscard]]
        Fixed ask_size() const noexcept {
            return {_ask_size, _quantity_precision};
        }

    private:
        FixedPrecision _price_precision;
        FixedPrecision _quantity_precision;
        FixedRaw _bid_price;
        FixedRaw _ask_price;
        FixedRaw _bid_size;
        FixedRaw _ask_size;
    };
}
