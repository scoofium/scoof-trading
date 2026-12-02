#pragma once

#include <cstdint>
#include <expected>
#include <optional>

#include "adapter/binance/protocol/Endpoints.h"
#include "adapter/binance/protocol/msg/AccountTrade.h"
#include "adapter/binance/protocol/msg/Income.h"
#include "adapter/binance/protocol/msg/Order.h"
#include "adapter/binance/protocol/msg/OrderUpdate.h"
#include "adapter/binance/protocol/msg/PositionChange.h"
#include "adapter/binance/protocol/msg/PositionRisk.h"
#include "adapter/common/details/ExecutionSkip.h"
#include "model/domain/Currencies.h"
#include "model/domain/Identifier.h"
#include "model/domain/Timestamp.h"
#include "model/funding/FundingPayment.h"
#include "model/instrument/Instrument.h"
#include "model/order/OrderParams.h"
#include "model/order/event/OrderFilled.h"
#include "model/position/PositionSnapshot.h"

namespace scoof::adapter::binance::details {
    using adapter::details::ExecutionSkip;

    using scoof::binance::FUNDING_FEE;

    // The client id a Binance order goes by: its clientOrderId, which Binance makes up for an
    // order placed without one, or else its orderId.
    [[nodiscard]]
    std::optional<ClientOrderId> client_order_id(const scoof::binance::OrderUpdate& order);
    [[nodiscard]]
    std::optional<ClientOrderId> client_order_id(const scoof::binance::Order& order);

    // Binance's id of an order, its orderId as text.
    [[nodiscard]]
    std::optional<VenueOrderId> venue_order_id(std::uint64_t order_id);

    // What `order` asks for, at `spec`'s precisions: for an order this program did not make.
    // Its type is the one it was placed as, which a stop's pushes keep apart from what it became
    // once triggered. Stops and take-profits are both trigger orders of the model's; a trailing
    // stop, an order closing the whole position (of no quantity) and Binance's own liquidations
    // are unsupported, as are the orders of a hedge-mode position. GTX is post-only, GTD good
    // till canceled, as the model has no expiry.
    [[nodiscard]]
    std::expected<OrderParams, ExecutionSkip> to_order_params(const InstrumentSpec& spec, const scoof::binance::OrderUpdate& order);
    [[nodiscard]]
    std::expected<OrderParams, ExecutionSkip> to_order_params(const InstrumentSpec& spec, const scoof::binance::Order& order);

    // The fill `order`, an ORDER_TRADE_UPDATE, reports, if its execution is a trade. Its
    // commission is what Binance charged, in its commission asset, from `currencies` or the
    // instrument's; zero in the settlement currency when Binance sends none.
    [[nodiscard]]
    std::expected<OrderFilled, ExecutionSkip> to_fill(const Instrument& instrument, const Currencies& currencies, const scoof::binance::OrderUpdate& order,
                                                      LocalTime ts_local);

    // The same of `trade`, a fill of the order `id` as GET /fapi/v1/userTrades lists it.
    [[nodiscard]]
    std::expected<OrderFilled, ExecutionSkip> to_fill(const Instrument& instrument, const Currencies& currencies, const scoof::binance::AccountTrade& trade,
                                                      const ClientOrderId& id, LocalTime ts_local);

    // A position of an ACCOUNT_UPDATE, made at `ts_venue`, as the model's. One-way mode only: a
    // side of a hedge-mode position is not the net position the model keeps.
    [[nodiscard]]
    std::expected<PositionSnapshot, ExecutionSkip> to_position_snapshot(const InstrumentSpec& spec, const scoof::binance::PositionChange& position,
                                                                        VenueTime ts_venue, LocalTime ts_local);
    // The same of GET /fapi/v3/positionRisk, with the mark and liquidation prices.
    [[nodiscard]]
    std::expected<PositionSnapshot, ExecutionSkip> to_position_snapshot(const InstrumentSpec& spec, const scoof::binance::PositionRisk& position, LocalTime ts_local);

    // `income`, the funding a perpetual of `instrument` paid or was paid, as the payment: what
    // the balance changed by, in its asset, from `currencies` or the instrument's. Binance's
    // income gives neither the rate nor the mark price. Not for income of another type.
    [[nodiscard]]
    std::expected<FundingPayment, ExecutionSkip> to_funding_payment(const Instrument& instrument, const Currencies& currencies, const scoof::binance::Income& income,
                                                                   LocalTime ts_local);
}
