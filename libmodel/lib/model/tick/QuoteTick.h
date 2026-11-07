#pragma once

#include <chrono>
#include <expected>
#include <optional>
#include <string_view>
#include <tuple>

#include "model/DataTraits.h"
#include "model/Message.h"
#include "model/domain/InstrumentId.h"
#include "model/domain/Price.h"
#include "model/domain/Quantity.h"
#include "model/domain/Timestamp.h"
#include "model/schema/Field.h"
#include "model/schema/FieldError.h"
#include "model/schema/Schema.h"
#include "tools/decimal/DynamicPrecision.h"
#include "tools/decimal/Fixed.h"
#include "tools/decimal/FixedValue.h"

namespace scoof {
    // The best bid and ask of an instrument on a venue, with their sizes, each side at one
    // precision: the instrument's. Never crossed: a venue's book matches a bid that reaches the
    // ask, so one above it is a missed update, not a market. A bid at the ask is allowed.
    class QuoteTick final: public Message {
    public:
        // Nothing unless the bid and the ask share a precision, and the two sizes one, neither
        // the DYNAMIC_PRECISION sentinel, and the bid is at most the ask.
        [[nodiscard]]
        static std::optional<QuoteTick> from(const InstrumentId& instrument_id, const Price<> bid, const Price<> ask, const Quantity<> bid_size,
                                             const Quantity<> ask_size, const VenueTime ts_venue, const LocalTime ts_local) noexcept {
            if (bid.precision() != ask.precision() || bid.precision() == DYNAMIC_PRECISION) {
                return std::nullopt;
            }
            if (bid_size.precision() != ask_size.precision() || bid_size.precision() == DYNAMIC_PRECISION) {
                return std::nullopt;
            }
            if (bid.raw() > ask.raw()) {
                return std::nullopt;
            }
            return QuoteTick(instrument_id, bid, ask, bid_size, ask_size, ts_venue, ts_local);
        }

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
        QuoteTick(const InstrumentId& instrument_id, const Price<> bid, const Price<> ask, const Quantity<> bid_size, const Quantity<> ask_size,
                  const VenueTime ts_venue, const LocalTime ts_local) noexcept:
            Message(ts_venue, ts_local),
            _instrument_id(instrument_id),
            _price_precision(bid.precision()),
            _quantity_precision(bid_size.precision()),
            _bid_price(bid.raw()),
            _ask_price(ask.raw()),
            _bid_size(bid_size.raw()),
            _ask_size(ask_size.raw()) {}

        InstrumentId _instrument_id;
        FixedPrecision _price_precision;
        FixedPrecision _quantity_precision;
        SignedFixedValue _bid_price;
        SignedFixedValue _ask_price;
        FixedValue _bid_size;
        FixedValue _ask_size;
    };

    template<>
    struct Schema<QuoteTick> {
        static constexpr std::string_view name = "quote";

        static constexpr std::tuple fields{
            Field{"instrument", [](const QuoteTick& quote) { return quote.instrument_id(); }},
            Field{"bid", [](const QuoteTick& quote) { return quote.bid(); }},
            Field{"ask", [](const QuoteTick& quote) { return quote.ask(); }},
            Field{"bid_size", [](const QuoteTick& quote) { return quote.bid_size(); }},
            Field{"ask_size", [](const QuoteTick& quote) { return quote.ask_size(); }},
            Field{"ts_venue", [](const QuoteTick& quote) { return quote.ts_venue(); }},
            Field{"ts_local", [](const QuoteTick& quote) { return quote.ts_local(); }},
        };

        // QuoteTick::from() refuses all of these too; this names the field at fault.
        [[nodiscard]]
        static std::expected<QuoteTick, FieldError> make(const InstrumentId& instrument_id, const Price<> bid, const Price<> ask, const Quantity<> bid_size, const Quantity<> ask_size,
                                                         const VenueTime ts_venue, const LocalTime ts_local) noexcept {
            if (bid.precision() == DYNAMIC_PRECISION) {
                return std::unexpected(FieldError{"bid"});
            }
            if (ask.precision() != bid.precision()) {
                return std::unexpected(FieldError{"ask"});
            }
            if (bid_size.precision() == DYNAMIC_PRECISION) {
                return std::unexpected(FieldError{"bid_size"});
            }
            if (ask_size.precision() != bid_size.precision()) {
                return std::unexpected(FieldError{"ask_size"});
            }
            const auto quote = QuoteTick::from(instrument_id, bid, ask, bid_size, ask_size, ts_venue, ts_local);
            if (!quote) {
                return std::unexpected(FieldError{"ask"}); // below the bid
            }
            return *quote;
        }
    };

    template<>
    struct DataTraits<QuoteTick> {
        static constexpr std::string_view name = "quotes"; // topic "data.quotes.<instrument id>"

        static std::string_view key(const QuoteTick& quote) noexcept {
            return quote.instrument_id().value();
        }
    };
}
