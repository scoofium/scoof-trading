#pragma once

// Internal to the parsers: reads one kind of message from its JSON.
//
// Readers ask for fields in the order Binance writes them, which makes each lookup find its
// field at the Object's cursor; see Object.

#include <vector>

#include "adapter/binance/protocol/msg/AccountTrades.h"
#include "adapter/binance/protocol/msg/AggTrades.h"
#include "adapter/binance/protocol/msg/AssetBalances.h"
#include "adapter/binance/protocol/msg/BookSnapshot.h"
#include "adapter/binance/protocol/msg/ExchangeInfo.h"
#include "adapter/binance/protocol/msg/Incomes.h"
#include "adapter/binance/protocol/msg/KlineHistory.h"
#include "adapter/binance/protocol/msg/ListenKey.h"
#include "adapter/binance/protocol/msg/Message.h"
#include "adapter/binance/protocol/msg/Order.h"
#include "adapter/binance/protocol/msg/Orders.h"
#include "adapter/binance/protocol/msg/PositionMode.h"
#include "adapter/binance/protocol/msg/PositionRisks.h"
#include "adapter/binance/protocol/msg/ServerTime.h"
#include "adapter/common/protocol/details/JsonFields.h"

namespace scoof::binance::details {
    namespace dom = simdjson::dom;
    using protocol::ParseErrc;
    using protocol::parse;
    using protocol::details::Fields;
    using protocol::details::Object;

    // The levels of `levels`, an array of [price, size] pairs, as both the streams and the REST
    // API write them; `key` names it.
    void read_levels(Fields& fields, dom::array levels, std::string_view key, std::vector<BookLevel>& out);

    // Pushes of the market streams, from their object, by their event type "e".
    void read_agg_trade(Fields& fields, Object& message, AggTrade& out);
    void read_book_ticker(Fields& fields, Object& message, BookTicker& out);
    void read_depth_update(Fields& fields, Object& message, DepthUpdate& out);
    void read_mark_price(Fields& fields, Object& message, MarkPrice& out);
    void read_force_order(Fields& fields, Object& message, ForceOrder& out);
    void read_kline_update(Fields& fields, Object& message, KlineUpdate& out);

    // Pushes of the user data stream.
    void read_order_update(Fields& fields, Object& message, OrderUpdate& out);
    void read_account_update(Fields& fields, Object& message, AccountUpdate& out);
    void read_listen_key_expired(Fields& fields, Object& message, ListenKeyExpired& out);

    // The REST API's answers, from their root: an object, or an array for lists.
    void read_exchange_info(Fields& fields, dom::element root, ExchangeInfo& out);
    void read_book_snapshot(Fields& fields, dom::element root, BookSnapshot& out);
    void read_klines(Fields& fields, dom::element root, KlineHistory& out);
    void read_agg_trades(Fields& fields, dom::element root, AggTrades& out);
    void read_server_time(Fields& fields, dom::element root, ServerTime& out);
    void read_listen_key(Fields& fields, dom::element root, ListenKey& out);
    void read_order(Fields& fields, dom::element root, Order& out);
    void read_orders(Fields& fields, dom::element root, Orders& out);
    void read_position_risks(Fields& fields, dom::element root, PositionRisks& out);
    void read_balances(Fields& fields, dom::element root, AssetBalances& out);
    void read_incomes(Fields& fields, dom::element root, Incomes& out);
    void read_account_trades(Fields& fields, dom::element root, AccountTrades& out);
    void read_position_mode(Fields& fields, dom::element root, PositionMode& out);
}
