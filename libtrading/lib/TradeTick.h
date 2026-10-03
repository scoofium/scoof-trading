#pragma once

#include <chrono>
#include <cstdint>
#include <optional>
#include <string_view>

#include "Message.h"
#include "data/DataTraits.h"
#include "decimal/FixedValue.h"
#include "domain/InstrumentId.h"
#include "domain/Price.h"
#include "domain/Quantity.h"
#include "str/CString.h"

namespace scoof {
    // Which side took liquidity in a trade: a buyer lifting an ask, or a seller hitting a bid.
    enum class AggressorSide: std::uint8_t {
        NoAggressor,
        Buyer,
        Seller,
    };

    // One trade on a venue: its price and size, at the instrument's precisions.
    class TradeTick final: public Message {
    public:
        static constexpr std::size_t MAX_TRADE_ID_LEN = 36; // fits a UUID

        // Nothing for a trade id longer than MAX_TRADE_ID_LEN.
        [[nodiscard]]
        static std::optional<TradeTick> from(const InstrumentId& instrument_id, const Price<> price, const Quantity<> size, const AggressorSide aggressor, const std::string_view trade_id, const std::chrono::milliseconds ts_event, const std::chrono::milliseconds ts_init) noexcept {
            const auto id = CString<MAX_TRADE_ID_LEN>::from(trade_id);
            if (!id) {
                return std::nullopt;
            }
            return TradeTick(instrument_id, price, size, aggressor, *id, ts_event, ts_init);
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
            return _trade_id.view();
        }

    private:
        TradeTick(const InstrumentId& instrument_id, const Price<> price, const Quantity<> size, const AggressorSide aggressor, const CString<MAX_TRADE_ID_LEN>& trade_id, const std::chrono::milliseconds ts_event, const std::chrono::milliseconds ts_init) noexcept:
            Message(ts_event, ts_init),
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
        CString<MAX_TRADE_ID_LEN> _trade_id;
    };

    template<>
    struct DataTraits<TradeTick> {
        static constexpr std::string_view name = "trades"; // topic "data.trades.<instrument id>"

        static std::string_view key(const TradeTick& trade) noexcept {
            return trade.instrument_id().value();
        }
    };
}
