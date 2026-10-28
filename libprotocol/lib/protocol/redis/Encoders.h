#pragma once

#include <optional>
#include <string>
#include <vector>

#include "model/bar/Bar.h"
#include "model/book/OrderBookDeltas.h"
#include "model/domain/Price.h"
#include "model/position/Position.h"
#include "model/schema/Schema.h"
#include "protocol/redis/details/SchemaText.h"

// The model's values as the fields of a Redis entry, a stream's or a hash's. Each encode()
// appends names and values, one after the other, to `out`, so that `out` may already hold what
// comes before them in a command: XADD's key and the entry's ID, say.
//
// Every value is text, as redis-cli shows it. Decimals are written at their precision, trailing
// zeros and all ("1.10" for 1.1 at precision 2), so that the precision is read back from the
// text; times are milliseconds since the Unix epoch; enums by the names their to_string() gives.
//
// A type with a model Schema (TradeTick, QuoteTick, FundingRate, OrderFilled) is written field by
// field, under its fields' names, in their order; an optional field without a value is left out.
// The others are written here:
//
//   bar:     bar_type, open, high, low, close, volume, ts_event, ts_init
//   book:    instrument, snapshot ("1" or "0"), sequence, price_precision, size_precision,
//            deltas: each "add,<side>,<price>,<size>", "update,<side>,<price>,<size>",
//            "delete,<side>,<price>" or "clear", with sides "bid" and "ask", joined by ';'
//            ("" for none), ts_event, ts_init. The precisions are given apart, as a book may
//            have no level to show them.
//   position: instrument, side ("flat", "long", "short"), quantity, average_price, mark,
//            realized_pnl, unrealized_pnl, funding, commissions (each "<currency>=<amount>",
//            joined by ';'), fills, ts_opened, ts_last. Every field is written, empty when it
//            has no value (average_price when flat; mark and unrealized_pnl without a mark),
//            so that writing a position over an earlier one in a hash leaves nothing of it.
namespace scoof::redis {
    template<HasSchema T>
    void encode(const T& item, std::vector<std::string>& out) {
        details::write_fields(item, out);
    }

    void encode(const Bar& bar, std::vector<std::string>& out);
    void encode(const OrderBookDeltas& deltas, std::vector<std::string>& out);

    // `position` valued at `mark`, the price it would close at, if known; its unrealized profit
    // is left empty without one, or when the mark is not at the instrument's precision.
    void encode(const Position& position, std::optional<Price<>> mark, std::vector<std::string>& out);
}
