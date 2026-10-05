#pragma once

#include <chrono>
#include <cstdint>
#include <expected>
#include <optional>
#include <string_view>

#include "bybit/msg/Execution.h"
#include "bybit/msg/Order.h"
#include "bybit/msg/Position.h"
#include "domain/Identifier.h"
#include "instrument/Instrument.h"
#include "order/Order.h"
#include "order/OrderEvents.h"
#include "position/PositionSnapshot.h"

namespace scoof::adapter::bybit::details {
    // Why a Bybit order, execution or position is not converted.
    enum class ExecutionSkip: std::uint8_t {
        not_a_trade, // an execution that pays funding, or settles or delivers a contract
        unsupported, // what the model has no form for: options, hedge-mode positions, and spot
                     // market buys, which Bybit sizes in the quote coin
        invalid,     // values that do not fit the instrument, or ids that do not fit the model's
    };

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
    std::expected<OrderFilled, ExecutionSkip> to_fill(const Instrument& instrument, const scoof::bybit::Execution& execution, std::chrono::milliseconds ts_init);

    // `position` as Bybit reports it. One-way mode only: a side of a hedge-mode position is
    // not the net position the model keeps.
    [[nodiscard]]
    std::expected<PositionSnapshot, ExecutionSkip> to_position_snapshot(const InstrumentSpec& spec, const scoof::bybit::Position& position,
                                                                      std::chrono::milliseconds ts_init);
}
