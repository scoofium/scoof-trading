#pragma once

#include <expected>
#include <string_view>

#include "adapter/binance/protocol/trade/TradeRequests.h"
#include "live/execution/OrderConversionError.h"
#include "model/order/ModifyOrder.h"
#include "model/order/Order.h"

namespace scoof::live::binance::details {
    // Whether Binance takes `id` as a newClientOrderId: 1 to 36 letters, digits and ".:/_-".
    [[nodiscard]]
    bool valid_client_order_id(std::string_view id) noexcept;

    // The request that places `order` of `symbol`, in one-way mode; it refers to both, which
    // must outlive it. Quantities go out as the model has them, in the base asset, as Binance
    // sizes its USDⓈ-M contracts. A stop is Binance's STOP (of a limit price) or STOP_MARKET,
    // which trigger as the model's do: a buy once the market rises to its stop price, a sell once
    // it falls to it. Post-only is the time in force GTX.
    //
    // Why not, for an order Binance could not take as it is: a client order id it does not take,
    // a quantity too large to say, or a limit order without its price.
    [[nodiscard]]
    std::expected<scoof::binance::PlaceOrder, OrderConversionError> to_place_order(std::string_view symbol, const Order& order);

    // The request that modifies `order` of `symbol` to `command`'s terms, referring to them:
    // Binance takes both the quantity, the order's whole, what has filled included, and the
    // price, so what the command leaves is the order's own. Why not for a command that changes
    // nothing, or an order Binance does not modify: only limit orders, and not their trigger.
    [[nodiscard]]
    std::expected<scoof::binance::ModifyOrder, OrderConversionError> to_modify_order(std::string_view symbol, const Order& order, const ModifyOrder& command);
}
