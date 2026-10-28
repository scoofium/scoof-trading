#pragma once

#include <optional>
#include <string>
#include <vector>

#include "model/bar/Bar.h"
#include "model/book/OrderBookDeltas.h"
#include "model/domain/Price.h"
#include "model/funding/FundingRate.h"
#include "model/order/event/OrderFilled.h"
#include "model/position/Position.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"

// The model's market data as the fields of a Redis stream entry, which the decoders of
// Decoders.h read back as they were. Each encode() appends names and values, one after the
// other, to `out`, so that `out` may already hold what comes before them in a command: XADD's
// key and the entry's ID, say.
//
// Every value is text, as redis-cli shows it. Decimals are written at their precision, trailing
// zeros and all ("1.10" for 1.1 at precision 2), so that the precision is read back from the
// text; times are milliseconds since the Unix epoch. Every entry of market data has ts_event
// and ts_init.
//
//   trade:   instrument, price, size, aggressor ("buyer", "seller", "none"), trade_id
//   quote:   instrument, bid, ask, bid_size, ask_size
//   bar:     bar_type, open, high, low, close, volume
//   funding: instrument, rate, funding_time, and mark_price when there is one
//   book:    instrument, snapshot ("1" or "0"), sequence, price_precision, size_precision, and
//            deltas: each "add,<side>,<price>,<size>", "update,<side>,<price>,<size>",
//            "delete,<side>,<price>" or "clear", with sides "bid" and "ask", joined by ';'
//            ("" for none). The precisions are given apart, as a book may have no level to
//            show them.
//   fill:    client_order_id, venue_order_id, instrument, trade_id, side ("buy", "sell"),
//            quantity, price, liquidity ("maker", "taker"), commission, commission_currency,
//            ts_event, ts_init
//   position: instrument, side ("flat", "long", "short"), quantity, average_price, mark,
//            realized_pnl, unrealized_pnl, funding, commissions (each "<currency>=<amount>",
//            joined by ';'), fills, ts_opened, ts_last. Every field is written, empty when it
//            has no value (average_price when flat; mark and unrealized_pnl without a mark),
//            so that writing a position over an earlier one in a hash leaves nothing of it.
namespace scoof::redis {
    void encode(const TradeTick& trade, std::vector<std::string>& out);
    void encode(const QuoteTick& quote, std::vector<std::string>& out);
    void encode(const Bar& bar, std::vector<std::string>& out);
    void encode(const FundingRate& funding, std::vector<std::string>& out);
    void encode(const OrderBookDeltas& deltas, std::vector<std::string>& out);
    void encode(const OrderFilled& fill, std::vector<std::string>& out);

    // `position` valued at `mark`, the price it would close at, if known; its unrealized profit
    // is left empty without one, or when the mark is not at the instrument's precision.
    void encode(const Position& position, std::optional<Price<>> mark, std::vector<std::string>& out);
}
