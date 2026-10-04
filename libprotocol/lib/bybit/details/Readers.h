#pragma once

// Internal to the parser: reads one kind of message from its JSON object.

#include <string_view>

#include "bybit/msg/BybitMessage.h"
#include "bybit/details/JsonFields.h"

namespace scoof::bybit::details {
    // Public topics; `topic` is the whole topic, e.g. "orderbook.50.BTCUSDT".
    void read_order_book(Fields& fields, dom::object message, std::string_view topic, OrderBookUpdate& out);
    void read_public_trades(Fields& fields, dom::object message, PublicTrades& out);
    void read_ticker(Fields& fields, dom::object message, Ticker& out);
    void read_kline(Fields& fields, dom::object message, std::string_view topic, KlineUpdate& out);

    // Items of private topics, from one element of the "data" array.
    void read_order(Fields& fields, dom::object item, Order& out);
    void read_execution(Fields& fields, dom::object item, Execution& out);
    void read_position(Fields& fields, dom::object item, Position& out);
    void read_wallet(Fields& fields, dom::object item, Wallet& out);
}
