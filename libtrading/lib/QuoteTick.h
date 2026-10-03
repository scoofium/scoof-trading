#pragma once

#include <chrono>

#include "Message.h"
#include "data/DataTraits.h"
#include "domain/InstrumentId.h"
#include "domain/Price.h"
#include "domain/Quantity.h"

namespace scoof {
    // The best bid and ask of an instrument on a venue, with their sizes.
    class QuoteTick final: public Message {
    public:
        explicit QuoteTick(const InstrumentId& instrument_id, FixedPrecision price_precision, FixedPrecision quantity_precision, SignedFixedValue bid_price, SignedFixedValue ask_price, FixedValue bid_size, FixedValue ask_size, std::chrono::milliseconds ts_event, std::chrono::milliseconds ts_init) noexcept:
            Message(ts_event, ts_init),
            _instrument_id(instrument_id),
            _price_precision(price_precision),
            _quantity_precision(quantity_precision),
            _bid_price(bid_price),
            _ask_price(ask_price),
            _bid_size(bid_size),
            _ask_size(ask_size){}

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
