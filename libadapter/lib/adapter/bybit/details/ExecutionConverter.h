#pragma once

#include <chrono>
#include <expected>
#include <optional>

#include "adapter/bybit/protocol/msg/Execution.h"
#include "adapter/bybit/protocol/msg/Order.h"
#include "adapter/bybit/protocol/msg/Position.h"
#include "adapter/common/details/ExecutionSkip.h"
#include "adapter/common/details/InstrumentConversion.h"
#include "model/domain/Identifier.h"
#include "model/domain/Timestamp.h"
#include "model/funding/FundingPayment.h"
#include "model/instrument/Instrument.h"
#include "model/order/Order.h"
#include "model/order/event/OrderEvent.h"
#include "model/position/PositionSnapshot.h"

namespace scoof::adapter::bybit::details {
    using adapter::details::ExecutionSkip;

    // The client id a Bybit order goes by: its orderLinkId, or, for an order without one, placed
    // elsewhere or by Bybit itself when liquidating, its orderId.
    [[nodiscard]]
    std::optional<ClientOrderId> client_order_id(const scoof::bybit::Order& order);

    [[nodiscard]]
    std::optional<ClientOrderId> client_order_id(const scoof::bybit::Execution& execution);

    // Whether Bybit sizes `order` in the quote coin, unlike the model: a spot market buy.
    [[nodiscard]]
    bool sized_in_quote(const scoof::bybit::Order& order) noexcept;

    // What `order` asks for, at `spec`'s precisions: for an order this program did not make.
    // A trigger price makes a stop order; PostOnly and RPI are limit orders that only rest.
    [[nodiscard]]
    std::expected<OrderParams, ExecutionSkip> to_order_params(const InstrumentSpec& spec, const scoof::bybit::Order& order);

    // `execution`, a trade of `instrument`, as a fill. Its commission is in the coin Bybit
    // charges: for spot the one received, for contracts the settlement coin; zero when it is
    // absent, as on topic "execution.fast".
    [[nodiscard]]
    std::expected<OrderFilled, ExecutionSkip> to_fill(const Instrument& instrument, const scoof::bybit::Execution& execution, LocalTime ts_local);

    // Whether `execution` pays or charges funding, rather than trades: execType "Funding".
    [[nodiscard]]
    bool is_funding(const scoof::bybit::Execution& execution) noexcept;

    // `execution`, funding of a contract of `instrument`, as the payment it made, in the
    // settlement coin. Bybit's execFee is what the position paid, below zero when it was paid
    // instead; the payment is the other way round. Its feeRate is the rate, its execPrice the
    // mark price. Not for spot, which has no funding, nor an execution without a fee or a rate.
    [[nodiscard]]
    std::expected<FundingPayment, ExecutionSkip> to_funding_payment(const Instrument& instrument, const scoof::bybit::Execution& execution,
                                                                   LocalTime ts_local);

    // `position` as Bybit reports it. One-way mode only: a side of a hedge-mode position is
    // not the net position the model keeps.
    [[nodiscard]]
    std::expected<PositionSnapshot, ExecutionSkip> to_position_snapshot(const InstrumentSpec& spec, const scoof::bybit::Position& position,
                                                                      LocalTime ts_local);
}
