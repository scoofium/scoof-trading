#include "ExecutionConverter.h"

#include <algorithm>
#include <string>
#include <type_traits>
#include <variant>

#include "decimal/FixedValue.h"

namespace scoof::adapter::bybit::details {
    namespace {
        namespace api = scoof::bybit;
        using protocol::Decimal;

        // The executions that are trades, which move a position; absent on "execution.fast",
        // which sends trades only.
        constexpr std::string_view TRADES[] = {"Trade", "AdlTrade", "BustTrade", "BlockTrade"};

        std::optional<Price<>> price(const InstrumentSpec& spec, const Decimal value) noexcept {
            return spec.make_price(Price<>(value.raw(), value.precision()));
        }

        std::optional<Quantity<>> quantity(const InstrumentSpec& spec, const Decimal value) noexcept {
            if (value.raw() < 0) {
                return std::nullopt;
            }
            return spec.make_quantity(Quantity<>(static_cast<FixedValue>(value.raw()), value.precision()));
        }

        // As Bybit sends it, finer than the tick if it is: an average, or a venue's estimate.
        // Nothing for zero, which Bybit sends for what does not apply.
        std::optional<Price<>> exact_price(const std::optional<Decimal> value) noexcept {
            if (!value || value->raw() == 0) {
                return std::nullopt;
            }
            return Price<>(value->raw(), value->precision());
        }

        std::optional<Money<>> money(const std::optional<Decimal> value) noexcept {
            if (!value) {
                return std::nullopt;
            }
            return Money<>(value->raw(), value->precision());
        }

        OrderSide side(const api::Side value) noexcept {
            return value == api::Side::Buy ? OrderSide::Buy : OrderSide::Sell;
        }

        std::optional<ClientOrderId> client_id(const std::string& link_id, const std::string& order_id) {
            return ClientOrderId::from(link_id.empty() ? order_id : link_id);
        }

        // The coin Bybit takes a fee on `execution` of `instrument` in.
        const Currency& fee_currency(const Instrument& instrument, const api::Execution& execution) noexcept {
            return std::visit([&](const auto& kind) -> const Currency& {
                if constexpr (std::is_same_v<std::decay_t<decltype(kind)>, CurrencyPair>) {
                    return execution.side == api::Side::Buy ? kind.base_currency() : kind.quote_currency();
                } else {
                    return kind.settlement_currency();
                }
            }, instrument);
        }
    }

    std::optional<ClientOrderId> client_order_id(const api::Order& order) {
        return client_id(order.order_link_id, order.order_id);
    }

    std::optional<ClientOrderId> client_order_id(const api::Execution& execution) {
        return client_id(execution.order_link_id, execution.order_id);
    }

    bool sized_in_quote(const api::Order& order) noexcept {
        return order.category == api::Category::Spot && order.order_type == api::OrderType::Market && order.side == api::Side::Buy;
    }

    std::expected<OrderParams, ExecutionSkip> to_order_params(const InstrumentSpec& spec, const api::Order& order) {
        if (order.category == api::Category::Option || sized_in_quote(order)) {
            return std::unexpected(ExecutionSkip::unsupported);
        }
        const auto id = client_order_id(order);
        const auto size = quantity(spec, order.qty);
        if (!id || !size || size->raw() == 0) {
            return std::unexpected(ExecutionSkip::invalid);
        }

        const auto trigger = exact_price(order.trigger_price);
        const bool limit = order.order_type == api::OrderType::Limit;
        OrderParams params{
            .client_order_id = *id,
            .side = side(order.side),
            .type = trigger ? (limit ? OrderType::StopLimit : OrderType::StopMarket) : (limit ? OrderType::Limit : OrderType::Market),
            .quantity = *size,
            .reduce_only = order.reduce_only,
        };
        if (limit) {
            params.price = order.price ? price(spec, *order.price) : std::nullopt;
            if (!params.price) {
                return std::unexpected(ExecutionSkip::invalid);
            }
        }
        if (trigger) {
            params.trigger_price = spec.make_price(*trigger);
            if (!params.trigger_price) {
                return std::unexpected(ExecutionSkip::invalid);
            }
        }
        switch (order.time_in_force) {
            case api::TimeInForce::GTC:
                params.time_in_force = TimeInForce::GoodTillCancel;
                break;
            case api::TimeInForce::IOC:
                params.time_in_force = TimeInForce::ImmediateOrCancel;
                break;
            case api::TimeInForce::FOK:
                params.time_in_force = TimeInForce::FillOrKill;
                break;
            case api::TimeInForce::PostOnly:
            case api::TimeInForce::RPI:
                params.time_in_force = TimeInForce::GoodTillCancel;
                params.post_only = limit;
                break;
        }
        return params;
    }

    std::expected<OrderFilled, ExecutionSkip> to_fill(const Instrument& instrument, const api::Execution& execution, const std::chrono::milliseconds ts_init) {
        if (execution.exec_type && !std::ranges::contains(TRADES, std::string_view(*execution.exec_type))) {
            return std::unexpected(ExecutionSkip::not_a_trade);
        }
        if (execution.category == api::Category::Option) {
            return std::unexpected(ExecutionSkip::unsupported);
        }
        const InstrumentSpec& spec = spec_of(instrument);
        const auto id = client_order_id(execution);
        const auto venue_id = VenueOrderId::from(execution.order_id);
        const auto trade_id = TradeId::from(execution.exec_id);
        const auto size = quantity(spec, execution.exec_qty);
        const auto at = price(spec, execution.exec_price);
        if (!id || !venue_id || !trade_id || !size || size->raw() == 0 || !at) {
            return std::unexpected(ExecutionSkip::invalid);
        }
        const Currency& currency = fee_currency(instrument, execution);
        return OrderFilled{
            .client_order_id = *id,
            .venue_order_id = *venue_id,
            .instrument_id = spec.id(),
            .trade_id = *trade_id,
            .side = side(execution.side),
            .last_quantity = *size,
            .last_price = *at,
            .liquidity_side = execution.is_maker ? LiquiditySide::Maker : LiquiditySide::Taker,
            .commission = money(execution.exec_fee).value_or(Money<>(0, currency.precision())),
            .commission_currency = currency,
            .ts_event = execution.exec_time,
            .ts_init = ts_init,
        };
    }

    std::expected<PositionSnapshot, ExecutionSkip> to_position_snapshot(const InstrumentSpec& spec, const api::Position& position, const std::chrono::milliseconds ts_init) {
        if (position.category == api::Category::Option || position.position_idx != 0) {
            return std::unexpected(ExecutionSkip::unsupported);
        }
        const auto size = quantity(spec, position.size);
        if (!size) {
            return std::unexpected(ExecutionSkip::invalid);
        }
        const bool flat = !position.side || size->raw() == 0;
        const auto entry = exact_price(position.entry_price);
        if (!flat && !entry) {
            return std::unexpected(ExecutionSkip::invalid);
        }
        return PositionSnapshot{
            .instrument_id = spec.id(),
            .side = flat ? PositionSide::Flat : *position.side == api::Side::Buy ? PositionSide::Long : PositionSide::Short,
            .quantity = *size,
            .entry_price = flat ? std::nullopt : entry,
            .mark_price = exact_price(position.mark_price),
            .liquidation_price = exact_price(position.liq_price),
            .unrealized_pnl = money(position.unrealised_pnl),
            .realized_pnl = money(position.cum_realised_pnl),
            .ts_event = position.updated_time.value_or(ts_init),
            .ts_init = ts_init,
        };
    }
}
