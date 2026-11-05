#pragma once

#include <array>
#include <chrono>
#include <cstddef>
#include <expected>
#include <optional>
#include <string_view>
#include <tuple>

#include "model/DataTraits.h"
#include "model/Message.h"
#include "model/domain/Identifier.h"
#include "model/domain/InstrumentId.h"
#include "model/domain/Price.h"
#include "model/domain/Quantity.h"
#include "model/schema/EnumField.h"
#include "model/schema/Field.h"
#include "model/schema/FieldError.h"
#include "model/schema/Schema.h"
#include "model/tick/AggressorSide.h"
#include "tools/decimal/FixedValue.h"

namespace scoof {
    // One trade on a venue: its price and size, at the instrument's precisions.
    class TradeTick final: public Message {
    public:
        static constexpr std::size_t MAX_TRADE_ID_LEN = TradeId::MAX_LEN; // fits a UUID

        // Nothing for a trade id that is empty, or longer than MAX_TRADE_ID_LEN.
        [[nodiscard]]
        static std::optional<TradeTick> from(const InstrumentId& instrument_id, const Price<> price, const Quantity<> size, const AggressorSide aggressor, const std::string_view trade_id, const std::chrono::milliseconds ts_venue, const std::chrono::milliseconds ts_local) noexcept {
            const auto id = TradeId::from(trade_id);
            if (!id) {
                return std::nullopt;
            }
            return TradeTick(instrument_id, price, size, aggressor, *id, ts_venue, ts_local);
        }

        [[nodiscard]]
        const InstrumentId& instrument_id() const noexcept {
            return _instrument_id;
        }

        [[nodiscard]]
        Price<> price() const noexcept {
            return Price<>(_price, _price_precision);
        }

        [[nodiscard]]
        Quantity<> size() const noexcept {
            return Quantity<>(_size, _size_precision);
        }

        [[nodiscard]]
        AggressorSide aggressor() const noexcept {
            return _aggressor;
        }

        [[nodiscard]]
        std::string_view trade_id() const noexcept {
            return _trade_id.value();
        }

    private:
        TradeTick(const InstrumentId& instrument_id, const Price<> price, const Quantity<> size, const AggressorSide aggressor, const TradeId& trade_id, const std::chrono::milliseconds ts_venue, const std::chrono::milliseconds ts_local) noexcept:
            Message(ts_venue, ts_local),
            _instrument_id(instrument_id),
            _price(price.raw()),
            _size(size.raw()),
            _price_precision(price.precision()),
            _size_precision(size.precision()),
            _aggressor(aggressor),
            _trade_id(trade_id) {}

        InstrumentId _instrument_id;
        SignedFixedValue _price;
        FixedValue _size;
        FixedPrecision _price_precision;
        FixedPrecision _size_precision;
        AggressorSide _aggressor;
        TradeId _trade_id;
    };

    template<>
    struct Schema<TradeTick> {
        static constexpr std::string_view name = "trade";

        static constexpr std::tuple fields{
            Field{"instrument", [](const TradeTick& trade) { return trade.instrument_id(); }},
            Field{"price", [](const TradeTick& trade) { return trade.price(); }},
            Field{"size", [](const TradeTick& trade) { return trade.size(); }},
            EnumField{"aggressor", [](const TradeTick& trade) { return trade.aggressor(); },
                      std::array{AggressorSide::Buyer, AggressorSide::Seller, AggressorSide::NoAggressor}},
            Field{"trade_id", [](const TradeTick& trade) { return trade.trade_id(); }},
            Field{"ts_venue", [](const TradeTick& trade) { return trade.ts_venue(); }},
            Field{"ts_local", [](const TradeTick& trade) { return trade.ts_local(); }},
        };

        [[nodiscard]]
        static std::expected<TradeTick, FieldError> make(const InstrumentId& instrument_id, const Price<> price, const Quantity<> size, const AggressorSide aggressor,
                                                         const std::string_view trade_id, const std::chrono::milliseconds ts_venue, const std::chrono::milliseconds ts_local) noexcept {
            auto trade = TradeTick::from(instrument_id, price, size, aggressor, trade_id, ts_venue, ts_local);
            if (!trade) {
                return std::unexpected(FieldError{"trade_id"}); // empty, or too long
            }
            return *trade;
        }
    };

    template<>
    struct DataTraits<TradeTick> {
        static constexpr std::string_view name = "trades"; // topic "data.trades.<instrument id>"

        static std::string_view key(const TradeTick& trade) noexcept {
            return trade.instrument_id().value();
        }
    };
}
