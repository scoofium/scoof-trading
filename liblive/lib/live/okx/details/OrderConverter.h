#pragma once

#include <expected>
#include <string>
#include <string_view>

#include "instrument/Instrument.h"
#include "live/execution/OrderConversionError.h"
#include "okx/enums/TradeMode.h"
#include "okx/instrument/ContractSizes.h"
#include "okx/trade/TradeRequests.h"
#include "order/ModifyOrder.h"
#include "order/Order.h"

namespace scoof::live::okx::details {
    // How orders are margined: spot ones, and those of swaps and futures.
    struct TradeModes final {
        scoof::okx::TradeMode spot = scoof::okx::TradeMode::Cash;
        scoof::okx::TradeMode derivatives = scoof::okx::TradeMode::Cross;
    };

    // Whether OKX takes `id` as a clOrdId: 1 to 32 letters and digits.
    [[nodiscard]]
    bool valid_cl_ord_id(std::string_view id) noexcept;

    // The request that places `order` of `instrument`, OKX's `inst_id`; it refers to `order` and
    // `inst_id`, which must outlive it. Sizes go out as OKX takes them: linear contracts' in
    // contracts, and a spot market order's in the base currency, as the model sizes it, though
    // OKX sizes a market buy in the quote currency by default.
    //
    // Why not, for an order OKX could not take as it is: stop orders, which are OKX's algo
    // orders; a post-only order that is not good till canceled; a client id OKX does not take; a
    // size that is no exact number of contracts.
    [[nodiscard]]
    std::expected<scoof::okx::PlaceOrder, OrderConversionError> to_place_order(const Instrument& instrument, std::string_view inst_id, const adapter::okx::ContractSizes& sizes,
                                                                      const TradeModes& modes, const Order& order);

    // The request that amends `order`, OKX's `inst_id`, to `command`'s terms, referring to both:
    // its size is the order's whole, what has filled included. Why not for a trigger price, or
    // a command that changes nothing.
    [[nodiscard]]
    std::expected<scoof::okx::AmendOrder, OrderConversionError> to_amend_order(std::string_view inst_id, const adapter::okx::ContractSizes& sizes, const Order& order,
                                                                      const ModifyOrder& command);
}
