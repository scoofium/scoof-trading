#pragma once

#include <array>
#include <cstddef>
#include <optional>
#include <string_view>

#include "protocol/redis/EntryFields.h"

// The names of the fields each kind of entry has, shared by the encoders and the decoders. The
// order of each list is the order a decoder binds what it found to, so the two change together.
namespace scoof::redis::details {
    inline constexpr std::string_view INSTRUMENT = "instrument";
    inline constexpr std::string_view TS_EVENT = "ts_event";
    inline constexpr std::string_view TS_INIT = "ts_init";

    inline constexpr std::string_view PRICE = "price";
    inline constexpr std::string_view SIZE = "size";
    inline constexpr std::string_view AGGRESSOR = "aggressor";
    inline constexpr std::string_view TRADE_ID = "trade_id";

    inline constexpr std::string_view BID = "bid";
    inline constexpr std::string_view ASK = "ask";
    inline constexpr std::string_view BID_SIZE = "bid_size";
    inline constexpr std::string_view ASK_SIZE = "ask_size";

    inline constexpr std::string_view BAR_TYPE = "bar_type";
    inline constexpr std::string_view OPEN = "open";
    inline constexpr std::string_view HIGH = "high";
    inline constexpr std::string_view LOW = "low";
    inline constexpr std::string_view CLOSE = "close";
    inline constexpr std::string_view VOLUME = "volume";

    inline constexpr std::string_view RATE = "rate";
    inline constexpr std::string_view FUNDING_TIME = "funding_time";
    inline constexpr std::string_view MARK_PRICE = "mark_price";

    inline constexpr std::string_view SNAPSHOT = "snapshot";
    inline constexpr std::string_view SEQUENCE = "sequence";
    inline constexpr std::string_view PRICE_PRECISION = "price_precision";
    inline constexpr std::string_view SIZE_PRECISION = "size_precision";
    inline constexpr std::string_view DELTAS = "deltas";

    inline constexpr std::string_view CLIENT_ORDER_ID = "client_order_id";
    inline constexpr std::string_view VENUE_ORDER_ID = "venue_order_id";
    inline constexpr std::string_view SIDE = "side";
    inline constexpr std::string_view QUANTITY = "quantity";
    inline constexpr std::string_view LIQUIDITY = "liquidity";
    inline constexpr std::string_view COMMISSION = "commission";
    inline constexpr std::string_view COMMISSION_CURRENCY = "commission_currency";

    inline constexpr std::string_view AVERAGE_PRICE = "average_price";
    inline constexpr std::string_view MARK = "mark";
    inline constexpr std::string_view REALIZED_PNL = "realized_pnl";
    inline constexpr std::string_view UNREALIZED_PNL = "unrealized_pnl";
    inline constexpr std::string_view FUNDING = "funding";
    inline constexpr std::string_view COMMISSIONS = "commissions";
    inline constexpr std::string_view FILLS = "fills";
    inline constexpr std::string_view TS_OPENED = "ts_opened";
    inline constexpr std::string_view TS_LAST = "ts_last";

    inline constexpr std::array TRADE_FIELDS{INSTRUMENT, PRICE, SIZE, AGGRESSOR, TRADE_ID, TS_EVENT, TS_INIT};
    inline constexpr std::array QUOTE_FIELDS{INSTRUMENT, BID, ASK, BID_SIZE, ASK_SIZE, TS_EVENT, TS_INIT};
    inline constexpr std::array BAR_FIELDS{BAR_TYPE, OPEN, HIGH, LOW, CLOSE, VOLUME, TS_EVENT, TS_INIT};
    inline constexpr std::array FUNDING_FIELDS{INSTRUMENT, RATE, FUNDING_TIME, MARK_PRICE, TS_EVENT, TS_INIT};
    inline constexpr std::array BOOK_FIELDS{INSTRUMENT, SNAPSHOT, SEQUENCE, PRICE_PRECISION, SIZE_PRECISION, DELTAS, TS_EVENT, TS_INIT};

    // The value of each of `names` in an entry, in their order; nothing for a name it lacks.
    template<std::size_t N>
    using Found = std::array<std::optional<std::string_view>, N>;

    // Finds `names` among `fields` in one pass. The first field of a name counts, as for
    // RedisStreamEntry::find(); fields of other names are passed over, so that a writer may add
    // fields that older readers do not know.
    template<std::size_t N, EntryFields F>
    [[nodiscard]]
    Found<N> gather(const F& fields, const std::array<std::string_view, N>& names) {
        Found<N> found{};
        const std::size_t size = fields.size();
        for (std::size_t i = 0; i < size; ++i) {
            const std::string_view name = fields.name(i);
            for (std::size_t k = 0; k < N; ++k) {
                if (names[k] == name) {
                    if (!found[k]) {
                        found[k] = std::string_view(fields.value(i));
                    }
                    break;
                }
            }
        }
        return found;
    }
}
