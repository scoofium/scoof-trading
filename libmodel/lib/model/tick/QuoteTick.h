#pragma once

#include <chrono>
#include <optional>
#include <string_view>

#include "model/DataTraits.h"
#include "model/Message.h"
#include "model/domain/InstrumentId.h"
#include "model/domain/Price.h"
#include "model/domain/Quantity.h"
#include "tools/decimal/DynamicPrecision.h"
#include "tools/decimal/Fixed.h"
#include "tools/decimal/FixedValue.h"

namespace scoof {
    // The best bid and ask of an instrument on a venue, with their sizes.
    class QuoteTick final: public Message {
    public:
        explicit QuoteTick(const InstrumentId& instrument_id, const FixedPrecision price_precision, const FixedPrecision quantity_precision, const SignedFixedValue bid_price,
                           const SignedFixedValue ask_price, const FixedValue bid_size, const FixedValue ask_size, const std::chrono::milliseconds ts_event,
                           const std::chrono::milliseconds ts_init) noexcept:
            Message(ts_event, ts_init),
            _instrument_id(instrument_id),
            _price_precision(price_precision),
            _quantity_precision(quantity_precision),
            _bid_price(bid_price),
            _ask_price(ask_price),
            _bid_size(bid_size),
            _ask_size(ask_size) {}

        [[nodiscard]]
        const InstrumentId& instrument_id() const noexcept {
            return _instrument_id;
        }

        [[nodiscard]]
        Price<> bid() const noexcept {
            return Price<>(_bid_price, _price_precision);
        }

        [[nodiscard]]
        Price<> ask() const noexcept {
            return Price<>(_ask_price, _price_precision);
        }

        // Halfway between the bid and the ask, exact: one digit finer than they are, so that the
        // mid of 1.00 and 1.01 is 1.005. Nothing when it is out of range.
        [[nodiscard]]
        std::optional<Price<>> mid_price() const noexcept {
            if (_price_precision + 1 >= DYNAMIC_PRECISION) {
                return std::nullopt;
            }
            // (bid + ask) / 2 one digit finer is (bid + ask) * 5.
            const auto sum = checked_add(bid(), ask());
            const auto mid = sum ? checked_mul(*sum, 5) : std::nullopt;
            if (!mid) {
                return std::nullopt;
            }
            return Price<>(mid->raw(), static_cast<FixedPrecision>(_price_precision + 1));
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
        InstrumentId _instrument_id;
        FixedPrecision _price_precision;
        FixedPrecision _quantity_precision;
        SignedFixedValue _bid_price;
        SignedFixedValue _ask_price;
        FixedValue _bid_size;
        FixedValue _ask_size;
    };

    template<>
    struct DataTraits<QuoteTick> {
        static constexpr std::string_view name = "quotes"; // topic "data.quotes.<instrument id>"

        static std::string_view key(const QuoteTick& quote) noexcept {
            return quote.instrument_id().value();
        }
    };
}
