#pragma once

#include <array>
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
#include "model/order/OrderSide.h"
#include "model/position/PositionSide.h"
#include "model/schema/EnumField.h"
#include "model/schema/Field.h"
#include "model/schema/FieldError.h"
#include "model/schema/Schema.h"
#include "tools/decimal/FixedValue.h"

namespace scoof {
    // A position of a contract that its venue closed, as its margin no longer covered it: the
    // side it was, what of it was closed, in the base currency at the instrument's size
    // precision, and its bankruptcy price, at which its margin is all lost, at the price
    // precision. The venue takes it over at that price, and closes it on the market with an
    // order of the other side (order_side()), which trades as any other.
    //
    // What venues push of liquidations is theirs to choose: Bybit and OKX both may leave some
    // out, so a stream of them is a sample of those that happened, not a full record.
    class Liquidation final: public Message {
    public:
        // Nothing for a side neither long nor short, or a size of zero.
        [[nodiscard]]
        static std::optional<Liquidation> from(const InstrumentId& instrument_id, const PositionSide side, const Price<> price, const Quantity<> size,
                                               const VenueTime ts_venue, const LocalTime ts_local) noexcept {
            if (side == PositionSide::Flat || size.raw() == 0) {
                return std::nullopt;
            }
            return Liquidation(instrument_id, side, price, size, ts_venue, ts_local);
        }

        [[nodiscard]]
        const InstrumentId& instrument_id() const noexcept {
            return _instrument_id;
        }

        // The side of the position liquidated: Long or Short.
        [[nodiscard]]
        PositionSide side() const noexcept {
            return _side;
        }

        // The side of the order that closes it: a long is sold, a short bought back.
        [[nodiscard]]
        OrderSide order_side() const noexcept {
            return _side == PositionSide::Long ? OrderSide::Sell : OrderSide::Buy;
        }

        // The bankruptcy price.
        [[nodiscard]]
        Price<> price() const noexcept {
            return Price<>(_price, _price_precision);
        }

        [[nodiscard]]
        Quantity<> size() const noexcept {
            return Quantity<>(_size, _size_precision);
        }

    private:
        Liquidation(const InstrumentId& instrument_id, const PositionSide side, const Price<> price, const Quantity<> size, const VenueTime ts_venue,
                    const LocalTime ts_local) noexcept:
            Message(ts_venue, ts_local),
            _instrument_id(instrument_id),
            _price(price.raw()),
            _size(size.raw()),
            _price_precision(price.precision()),
            _size_precision(size.precision()),
            _side(side) {}

        InstrumentId _instrument_id;
        SignedFixedValue _price;
        FixedValue _size;
        FixedPrecision _price_precision;
        FixedPrecision _size_precision;
        PositionSide _side;
    };

    template<>
    struct Schema<Liquidation> {
        static constexpr std::string_view name = "liquidation";

        static constexpr std::tuple fields{
            Field{"instrument", [](const Liquidation& liquidation) { return liquidation.instrument_id(); }},
            EnumField{"side", [](const Liquidation& liquidation) { return liquidation.side(); }, std::array{PositionSide::Long, PositionSide::Short}},
            Field{"price", [](const Liquidation& liquidation) { return liquidation.price(); }},
            Field{"size", [](const Liquidation& liquidation) { return liquidation.size(); }},
            Field{"ts_venue", [](const Liquidation& liquidation) { return liquidation.ts_venue(); }},
            Field{"ts_local", [](const Liquidation& liquidation) { return liquidation.ts_local(); }},
        };

        [[nodiscard]]
        static std::expected<Liquidation, FieldError> make(const InstrumentId& instrument_id, const PositionSide side, const Price<> price, const Quantity<> size,
                                                           const VenueTime ts_venue, const LocalTime ts_local) noexcept {
            auto liquidation = Liquidation::from(instrument_id, side, price, size, ts_venue, ts_local);
            if (!liquidation) {
                return std::unexpected(FieldError{side == PositionSide::Flat ? "side" : "size"});
            }
            return *liquidation;
        }
    };

    template<>
    struct DataTraits<Liquidation> {
        static constexpr std::string_view name = "liquidations"; // topic "data.liquidations.<instrument id>"

        static std::string_view key(const Liquidation& liquidation) noexcept {
            return liquidation.instrument_id().value();
        }
    };
}
