#pragma once

// Internal to the parser: reads the "result" of one REST endpoint.

#include "adapter/bybit/protocol/msg/ExecutionsPage.h"
#include "adapter/bybit/protocol/msg/InstrumentInfo.h"
#include "adapter/bybit/protocol/msg/InstrumentsPage.h"
#include "adapter/bybit/protocol/msg/KlineHistory.h"
#include "adapter/bybit/protocol/msg/OrderAck.h"
#include "adapter/bybit/protocol/msg/OrdersPage.h"
#include "adapter/bybit/protocol/msg/PositionsPage.h"
#include "adapter/bybit/protocol/msg/RecentTrades.h"
#include "adapter/bybit/protocol/msg/ServerTime.h"
#include "adapter/bybit/protocol/msg/WalletBalance.h"
#include "adapter/common/protocol/details/JsonFields.h"

namespace scoof::bybit::details {
    using protocol::details::Fields;
    using protocol::details::Object;

    void read_instruments(Fields& fields, Object& result, InstrumentsPage& out);
    void read_kline_history(Fields& fields, Object& result, KlineHistory& out);
    void read_recent_trades(Fields& fields, Object& result, RecentTrades& out);
    void read_server_time(Fields& fields, Object& result, ServerTime& out);
    void read_order_ack(Fields& fields, Object& result, OrderAck& out);
    void read_orders_page(Fields& fields, Object& result, OrdersPage& out);
    void read_positions_page(Fields& fields, Object& result, PositionsPage& out);
    void read_executions_page(Fields& fields, Object& result, ExecutionsPage& out);
    void read_wallet_balance(Fields& fields, Object& result, WalletBalance& out);
}
