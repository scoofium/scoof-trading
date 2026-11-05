#include "adapter/okx/details/ExecutionConverter.h"

#include <string_view>
#include <type_traits>
#include <variant>

#include "adapter/common/details/Decimals.h"
#include "model/instrument/CryptoPerpetual.h"
#include "protocol/okx/Endpoints.h"

namespace scoof::adapter::okx::details {
    namespace {
        namespace api = scoof::okx;
        using adapter::details::Decimal;
        using adapter::details::DEFAULT_CURRENCY_PRECISION;
        using adapter::details::exact_price;
        using adapter::details::money;
        using adapter::details::price;
        using adapter::details::to_money;

        OrderSide side(const api::Side value) noexcept {
            return value == api::Side::Buy ? OrderSide::Buy : OrderSide::Sell;
        }

        // The currencies of `instrument`: what a fee may be charged in.
        const Currency* currency_of(const Instrument& instrument, const std::string_view symbol) noexcept {
            return std::visit([&](const auto& kind) -> const Currency* {
                if (kind.base_currency().symbol() == symbol) {
                    return &kind.base_currency();
                }
                if (kind.quote_currency().symbol() == symbol) {
                    return &kind.quote_currency();
                }
                if constexpr (!std::is_same_v<std::decay_t<decltype(kind)>, CurrencyPair>) {
                    if (kind.settlement_currency().symbol() == symbol) {
                        return &kind.settlement_currency();
                    }
                }
                return nullptr;
            }, instrument);
        }

        // Where a fee goes when OKX names no currency for it.
        const Currency& default_fee_currency(const Instrument& instrument) noexcept {
            return std::visit([](const auto& kind) -> const Currency& {
                if constexpr (std::is_same_v<std::decay_t<decltype(kind)>, CurrencyPair>) {
                    return kind.quote_currency();
                } else {
                    return kind.settlement_currency();
                }
            }, instrument);
        }
    }

    std::optional<ClientOrderId> client_order_id(const api::Order& order) {
        return ClientOrderId::from(order.cl_ord_id.empty() ? order.ord_id : order.cl_ord_id);
    }

    bool sized_in_quote(const api::Order& order) noexcept {
        return order.inst_type == api::InstType::Spot && order.ord_type == api::OrderType::Market && order.side == api::Side::Buy;
    }

    std::expected<OrderParams, ExecutionSkip> to_order_params(const InstrumentSpec& spec, const ContractSizes& sizes, const api::Order& order) {
        if (order.inst_type == api::InstType::Option || sized_in_quote(order)) {
            return std::unexpected(ExecutionSkip::unsupported);
        }
        const auto id = client_order_id(order);
        const auto size = sizes.quantity(spec, order.inst_id, order.size);
        if (!id || !size || size->raw() == 0) {
            return std::unexpected(ExecutionSkip::invalid);
        }
        OrderParams params{.client_order_id = *id, .side = side(order.side), .quantity = *size, .reduce_only = order.reduce_only};
        switch (order.ord_type) {
            case api::OrderType::Market:
            case api::OrderType::OptimalLimitIoc:
                params.type = OrderType::Market;
                params.time_in_force = TimeInForce::ImmediateOrCancel;
                return params;
            case api::OrderType::Limit:
                params.time_in_force = TimeInForce::GoodTillCancel;
                break;
            case api::OrderType::PostOnly:
                params.time_in_force = TimeInForce::GoodTillCancel;
                params.post_only = true;
                break;
            case api::OrderType::Ioc:
                params.time_in_force = TimeInForce::ImmediateOrCancel;
                break;
            case api::OrderType::Fok:
                params.time_in_force = TimeInForce::FillOrKill;
                break;
            case api::OrderType::Mmp:
            case api::OrderType::MmpAndPostOnly:
            case api::OrderType::OpFok:
                return std::unexpected(ExecutionSkip::unsupported); // options' market maker protection
        }
        params.type = OrderType::Limit;
        params.price = order.price ? price(spec, *order.price) : std::nullopt;
        if (!params.price) {
            return std::unexpected(ExecutionSkip::invalid);
        }
        return params;
    }

    std::expected<FundingPayment, ExecutionSkip> to_funding_payment(const Instrument& instrument, const Currencies& currencies, const api::Bill& bill,
                                                                   const std::chrono::milliseconds ts_local) {
        if (bill.type != api::FUNDING_BILL_TYPE || bill.inst_type != "SWAP" || !std::holds_alternative<CryptoPerpetual>(instrument)) {
            return std::unexpected(ExecutionSkip::unsupported);
        }
        if (bill.ccy.empty()) {
            return std::unexpected(ExecutionSkip::invalid);
        }
        const Currency* named = currency_of(instrument, bill.ccy);
        if (named == nullptr) {
            named = currencies.find(bill.ccy);
        }
        const auto currency = named ? std::optional(*named) : Currency::from(DEFAULT_CURRENCY_PRECISION, bill.ccy);
        if (!currency) {
            return std::unexpected(ExecutionSkip::invalid);
        }
        return FundingPayment{
            .instrument_id = spec_of(instrument).id(),
            .currency = *currency,
            .amount = adapter::details::to_money(bill.bal_chg),
            .rate = std::nullopt,
            .mark_price = std::nullopt,
            .ts_venue = bill.ts,
            .ts_local = ts_local,
        };
    }

    std::expected<OrderFilled, ExecutionSkip> to_fill(const Instrument& instrument, const ContractSizes& sizes, const Currencies& currencies, const api::Order& order,
                                                      const std::chrono::milliseconds ts_local) {
        if (order.trade_id.empty() || !order.fill_size || order.fill_size->raw() == 0 || !order.fill_price) {
            return std::unexpected(ExecutionSkip::no_fill);
        }
        if (order.inst_type == api::InstType::Option) {
            return std::unexpected(ExecutionSkip::unsupported);
        }
        const InstrumentSpec& spec = spec_of(instrument);
        const auto id = client_order_id(order);
        const auto venue_id = VenueOrderId::from(order.ord_id);
        const auto trade_id = TradeId::from(order.trade_id);
        const auto size = sizes.quantity(spec, order.inst_id, *order.fill_size);
        const auto at = price(spec, *order.fill_price);
        if (!id || !venue_id || !trade_id || !size || size->raw() == 0 || !at) {
            return std::unexpected(ExecutionSkip::invalid);
        }

        // OKX's fee is below zero when charged; the model's commission above.
        const Currency* named = order.fill_fee_ccy.empty() ? nullptr : currency_of(instrument, order.fill_fee_ccy);
        if (named == nullptr && !order.fill_fee_ccy.empty()) {
            named = currencies.find(order.fill_fee_ccy);
        }
        std::optional<Currency> fee_currency = named ? std::optional(*named) : std::nullopt;
        if (!fee_currency && !order.fill_fee_ccy.empty()) {
            fee_currency = Currency::from(DEFAULT_CURRENCY_PRECISION, order.fill_fee_ccy);
        }
        if (!fee_currency) {
            fee_currency = default_fee_currency(instrument);
        }
        const auto fee = order.fill_fee ? to_money(Decimal(-order.fill_fee->raw(), order.fill_fee->precision())) : Money<>(0, fee_currency->precision());

        return OrderFilled{
            .client_order_id = *id,
            .venue_order_id = *venue_id,
            .instrument_id = spec.id(),
            .trade_id = *trade_id,
            .side = side(order.side),
            .last_quantity = *size,
            .last_price = *at,
            .liquidity_side = order.exec_type == "M" ? LiquiditySide::Maker : LiquiditySide::Taker,
            .commission = fee,
            .commission_currency = *fee_currency,
            .ts_venue = order.fill_time.value_or(order.updated_time),
            .ts_local = ts_local,
        };
    }

    std::expected<PositionSnapshot, ExecutionSkip> to_position_snapshot(const InstrumentSpec& spec, const ContractSizes& sizes, const api::Position& position,
                                                                      const std::chrono::milliseconds ts_local) {
        if (position.inst_type == api::InstType::Option || position.inst_type == api::InstType::Margin || position.pos_side != api::PositionSide::Net) {
            return std::unexpected(ExecutionSkip::unsupported);
        }
        // In contracts, below zero when short.
        const Decimal contracts(position.pos.raw() < 0 ? -position.pos.raw() : position.pos.raw(), position.pos.precision());
        const auto size = sizes.quantity(spec, position.inst_id, contracts);
        if (!size) {
            return std::unexpected(ExecutionSkip::invalid);
        }
        const bool flat = size->raw() == 0;
        const auto entry = exact_price(position.avg_price);
        if (!flat && !entry) {
            return std::unexpected(ExecutionSkip::invalid);
        }
        return PositionSnapshot{
            .instrument_id = spec.id(),
            .side = flat ? PositionSide::Flat : position.pos.raw() > 0 ? PositionSide::Long : PositionSide::Short,
            .quantity = *size,
            .entry_price = flat ? std::nullopt : entry,
            .mark_price = exact_price(position.mark_price),
            .liquidation_price = exact_price(position.liq_price),
            .unrealized_pnl = money(position.upl),
            .ts_venue = position.updated_time,
            .ts_local = ts_local,
        };
    }
}
