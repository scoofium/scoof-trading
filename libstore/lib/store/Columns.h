#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include "decimal/FixedValue.h"
#include "domain/InstrumentId.h"

namespace scoof::store {
    // The unit of a timestamp column stored as plain integers. A column of Parquet's TIMESTAMP
    // type carries its own unit, and this is not used for it.
    enum class TimeUnit: std::uint8_t {
        seconds,
        milliseconds,
        microseconds,
        nanoseconds,
    };

    // Where a file's rows say what instrument they are of: the id given here, for a file of one
    // instrument, as many are; else a column of instrument ids, such as "BTCUSDT.BYBIT", or of
    // symbols alone, such as "BTCUSDT", when the venue is given.
    struct InstrumentSource final {
        std::optional<InstrumentId> id;    // every row's, when set
        std::string column = "instrument_id";
        std::optional<std::string> venue;  // when set, the column holds symbols of this venue
    };

    // Timestamps: of the event at the venue, and of its arrival, which defaults to the event's,
    // each with the unit of its integers, as files mix them: an exchange's in milliseconds, the
    // recorder's own clock in nanoseconds. Times are kept in milliseconds, so finer ones are
    // truncated toward the past.
    struct TimeColumns final {
        std::string ts_event = "ts_event";
        TimeUnit ts_event_unit = TimeUnit::milliseconds;
        std::optional<std::string> ts_init;
        TimeUnit ts_init_unit = TimeUnit::milliseconds;
    };

    // Prices and quantities are taken from decimal, string, floating-point or integer columns,
    // each value rounded half away from zero to the precision given, as Fixed parses them.
    // Floating-point values are read as the shortest decimal that is the same double, 0.1 as
    // "0.1": the value the writer meant, not its binary approximation. Integers are values,
    // not raw units: 42 is 42.0.

    // A file of trades: one row per trade.
    struct TradeColumns final {
        InstrumentSource instrument;
        TimeColumns time;
        std::string price = "price";
        std::string size = "size";
        // "buy" or "sell", in any case, or the first letter alone; null or empty for no
        // aggressor. No column at all means no aggressor for every trade.
        std::optional<std::string> aggressor = "side";
        // Instead of `aggressor`, when set: booleans, true when the buyer was the maker, so the
        // seller the aggressor, as Binance gives it ("is_buyer_maker", or "m").
        std::optional<std::string> buyer_maker;
        std::string trade_id = "trade_id"; // strings, or integers taken as their digits
        FixedPrecision price_precision = 0;
        FixedPrecision size_precision = 0;
    };

    // A file of best bid and ask quotes: one row per quote.
    struct QuoteColumns final {
        InstrumentSource instrument;
        TimeColumns time;
        std::string bid_price = "bid_price";
        std::string ask_price = "ask_price";
        std::string bid_size = "bid_size";
        std::string ask_size = "ask_size";
        FixedPrecision price_precision = 0;
        FixedPrecision size_precision = 0;
    };
}
