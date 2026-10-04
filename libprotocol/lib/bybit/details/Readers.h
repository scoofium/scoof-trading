#pragma once

// Internal to the parser: reads one kind of message from its JSON object.
//
// Readers ask for fields in the order Bybit writes them, which makes each lookup find its field
// at the Object's cursor; see Object.

#include <string_view>

#include "bybit/msg/Message.h"
#include "details/JsonFields.h"

namespace scoof::bybit::details {
    namespace dom = simdjson::dom;
    using protocol::ParseErrc;
    using protocol::parse;
    using protocol::details::Fields;
    using protocol::details::Object;

    // Public topics; `topic` is the whole topic, e.g. "orderbook.50.BTCUSDT".
    void read_order_book(Fields& fields, Object& message, std::string_view topic, OrderBookUpdate& out);
    void read_public_trades(Fields& fields, Object& message, PublicTrades& out);
    void read_ticker(Fields& fields, Object& message, Ticker& out);
    void read_kline(Fields& fields, Object& message, std::string_view topic, KlineUpdate& out);

    // Items of private topics, from one element of the "data" array.
    void read_order(Fields& fields, Object& item, Order& out);
    void read_execution(Fields& fields, Object& item, Execution& out);
    void read_position(Fields& fields, Object& item, Position& out);
    void read_wallet(Fields& fields, Object& item, Wallet& out);
}
