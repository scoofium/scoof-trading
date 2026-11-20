#pragma once

#include <expected>
#include <string>
#include <string_view>

#include "adapter/bybit/instrument/BybitSymbol.h"
#include "adapter/bybit/protocol/trade/TradeRequests.h"
#include "live/execution/OrderConversionError.h"
#include "model/order/ModifyOrder.h"
#include "model/order/Order.h"

namespace scoof::live::bybit::details {
    // Whether Bybit takes `id` as an orderLinkId: 1 to 36 letters, digits, '-' and '_'.
    [[nodiscard]]
    bool valid_order_link_id(std::string_view id) noexcept;

    // The request that places `order` of `symbol`; it refers to both, which must outlive it.
    // Quantities go out as the model has them, which Bybit sizes alike, but for a spot market
    // order's, which is said to be in the base coin, as Bybit sizes a market buy in the quote
    // coin by default. A stop is a conditional order, triggered as the market rises to it for
    // a buy and falls to it for a sell. Reduce-only goes out for contracts only: Bybit has it
    // for no spot order.
    //
    // Why not, for an order Bybit could not take as it is: an option's; a stop on spot, whose
    // conditional orders this client does not place; an order link id Bybit does not take.
    [[nodiscard]]
    std::expected<scoof::bybit::PlaceOrder, OrderConversionError> to_place_order(const adapter::bybit::BybitSymbol& symbol, const Order& order);

    // The request that amends `order` of `symbol` to `command`'s terms, referring to them: its
    // qty is the order's whole, what has filled included. Why not for a command that changes
    // nothing, or a trigger price for an order without one.
    [[nodiscard]]
    std::expected<scoof::bybit::AmendOrder, OrderConversionError> to_amend_order(const adapter::bybit::BybitSymbol& symbol, const Order& order, const ModifyOrder& command);
}
