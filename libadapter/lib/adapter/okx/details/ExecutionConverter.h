#pragma once

#include <chrono>
#include <expected>
#include <optional>

#include "adapter/common/details/ExecutionSkip.h"
#include "adapter/common/details/InstrumentConversion.h"
#include "adapter/okx/instrument/ContractSizes.h"
#include "model/domain/Currencies.h"
#include "model/domain/Identifier.h"
#include "model/funding/FundingPayment.h"
#include "model/instrument/Instrument.h"
#include "model/order/OrderParams.h"
#include "model/order/event/OrderFilled.h"
#include "model/position/PositionSnapshot.h"
#include "protocol/okx/msg/Bill.h"
#include "protocol/okx/msg/Order.h"
#include "protocol/okx/msg/Position.h"

namespace scoof::adapter::okx::details {
    using adapter::details::ExecutionSkip;

    // The client id an OKX order goes by: its clOrdId, or, for an order without one, placed
    // elsewhere, its ordId.
    [[nodiscard]]
    std::optional<ClientOrderId> client_order_id(const scoof::okx::Order& order);

    // Whether OKX sizes `order` in the quote currency, unlike the model: a spot market buy.
    [[nodiscard]]
    bool sized_in_quote(const scoof::okx::Order& order) noexcept;

    // What `order` asks for, at `spec`'s precisions and with linear contracts' sizes in the base
    // currency: for an order this program did not make. OKX's order types are time-in-force
    // and post-only as well: "ioc" is an immediate-or-cancel limit order, "optimal_limit_ioc"
    // one at the best price, taken as a market order.
    [[nodiscard]]
    std::expected<OrderParams, ExecutionSkip> to_order_params(const InstrumentSpec& spec, const ContractSizes& sizes, const scoof::okx::Order& order);

    // The fill `order`, a push of channel "orders", reports. Its commission is what OKX charged,
    // its fillFee negated, in fillFeeCcy, from `currencies` or the instrument's; zero in the
    // instrument's settlement or quote currency when OKX names none.
    [[nodiscard]]
    std::expected<OrderFilled, ExecutionSkip> to_fill(const Instrument& instrument, const ContractSizes& sizes, const Currencies& currencies,
                                                      const scoof::okx::Order& order, std::chrono::milliseconds ts_local);

    // `bill`, of funding a swap of `instrument` paid or was paid, as the payment: what the
    // balance changed by, in the bill's currency, from `currencies` or the instrument's. OKX's
    // bills give neither the rate nor the mark price. Not for a bill of another type, or of
    // another kind of instrument than a swap.
    [[nodiscard]]
    std::expected<FundingPayment, ExecutionSkip> to_funding_payment(const Instrument& instrument, const Currencies& currencies, const scoof::okx::Bill& bill,
                                                                   std::chrono::milliseconds ts_local);

    // `position` as OKX reports it. Net (one-way) mode only: a side of a long/short-mode
    // position is not the net position the model keeps.
    [[nodiscard]]
    std::expected<PositionSnapshot, ExecutionSkip> to_position_snapshot(const InstrumentSpec& spec, const ContractSizes& sizes, const scoof::okx::Position& position,
                                                                      std::chrono::milliseconds ts_local);
}
