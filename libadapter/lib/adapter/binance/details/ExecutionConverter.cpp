#include "adapter/binance/details/ExecutionConverter.h"

#include <charconv>
#include <iterator>
#include <string_view>
#include <type_traits>
#include <variant>

#include "adapter/common/details/Decimals.h"
#include "adapter/common/details/InstrumentConversion.h"

namespace scoof::adapter::binance::details {
    namespace {
        namespace api = scoof::binance;
        using adapter::details::DEFAULT_CURRENCY_PRECISION;
        using adapter::details::Decimal;
        using adapter::details::exact_price;
        using adapter::details::money;
        using adapter::details::price;
        using adapter::details::quantity;
        using adapter::details::to_money;

        // The decimal text of `number`, in `buffer`.
        [[nodiscard]]
        std::string_view text_of(const std::uint64_t number, char (&buffer)[24]) noexcept {
            const auto written = std::to_chars(std::begin(buffer), std::end(buffer), number);
            return {buffer, written.ptr};
        }

        OrderSide side(const api::Side value) noexcept {
            return value == api::Side::Buy ? OrderSide::Buy : OrderSide::Sell;
        }

        // The settlement currency of `instrument`, a contract's; the quote currency of a pair.
        const Currency& settlement_of(const Instrument& instrument) noexcept {
            return std::visit([](const auto& kind) -> const Currency& {
                if constexpr (std::is_same_v<std::decay_t<decltype(kind)>, CurrencyPair>) {
                    return kind.quote_currency();
                } else {
                    return kind.settlement_currency();
                }
            }, instrument);
        }

        // The currency `asset` names, from the instrument's, then `currencies`, else made at the
        // default precision; nothing if it is not one, as an asset name too long.
        [[nodiscard]]
        std::optional<Currency> currency_named(const Instrument& instrument, const Currencies& currencies, const std::string_view asset) {
            const std::optional<Currency> own = std::visit([&](const auto& kind) -> std::optional<Currency> {
                if (kind.base_currency().symbol() == asset) {
                    return kind.base_currency();
                }
                if (kind.quote_currency().symbol() == asset) {
                    return kind.quote_currency();
                }
                if constexpr (!std::is_same_v<std::decay_t<decltype(kind)>, CurrencyPair>) {
                    if (kind.settlement_currency().symbol() == asset) {
                        return kind.settlement_currency();
                    }
                }
                return std::nullopt;
            }, instrument);
            if (own) {
                return own;
            }
            if (const Currency* known = currencies.find(asset)) {
                return *known;
            }
            return Currency::from(DEFAULT_CURRENCY_PRECISION, asset);
        }

        // What an order of either kind, pushed or from REST, says of its terms.
        struct Terms final {
            std::string_view client_id;
            std::uint64_t order_id = 0;
            api::Side side = api::Side::Buy;
            api::OrderType type = api::OrderType::Limit;
            std::optional<api::TimeInForce> time_in_force{};
            Decimal quantity{0, 0};
            Decimal price{0, 0};
            std::optional<Decimal> stop_price{};
            bool reduce_only = false;
            bool close_position = false;
            api::PositionSide position_side = api::PositionSide::Both;
        };

        [[nodiscard]]
        std::optional<ClientOrderId> id_of(const std::string_view client_id, const std::uint64_t order_id) {
            if (!client_id.empty()) {
                return ClientOrderId::from(client_id);
            }
            char buffer[24];
            return ClientOrderId::from(text_of(order_id, buffer));
        }

        [[nodiscard]]
        std::expected<OrderParams, ExecutionSkip> params_of(const InstrumentSpec& spec, const Terms& terms) {
            if (terms.close_position || terms.position_side != api::PositionSide::Both) {
                return std::unexpected(ExecutionSkip::unsupported);
            }
            const auto id = id_of(terms.client_id, terms.order_id);
            const auto size = quantity(spec, terms.quantity);
            if (!id || !size || size->raw() == 0) {
                return std::unexpected(ExecutionSkip::invalid);
            }
            OrderParams params{.client_order_id = *id, .side = side(terms.side), .quantity = *size, .reduce_only = terms.reduce_only};
            bool limit = false;
            bool trigger = false;
            switch (terms.type) {
                case api::OrderType::Limit:
                    limit = true;
                    break;
                case api::OrderType::Market:
                    break;
                case api::OrderType::Stop:
                case api::OrderType::TakeProfit:
                    limit = true;
                    trigger = true;
                    break;
                case api::OrderType::StopMarket:
                case api::OrderType::TakeProfitMarket:
                    trigger = true;
                    break;
                case api::OrderType::TrailingStopMarket:
                case api::OrderType::Liquidation:
                    return std::unexpected(ExecutionSkip::unsupported);
            }
            params.type = trigger ? (limit ? OrderType::StopLimit : OrderType::StopMarket) : (limit ? OrderType::Limit : OrderType::Market);
            if (limit) {
                params.price = price(spec, terms.price);
                if (!params.price) {
                    return std::unexpected(ExecutionSkip::invalid);
                }
            }
            if (trigger) {
                const auto at = exact_price(terms.stop_price);
                params.trigger_price = at ? spec.make_price(*at) : std::nullopt;
                if (!params.trigger_price) {
                    return std::unexpected(ExecutionSkip::invalid);
                }
            }
            switch (terms.time_in_force.value_or(api::TimeInForce::Gtc)) {
                case api::TimeInForce::Gtc:
                case api::TimeInForce::Gtd:
                    params.time_in_force = TimeInForce::GoodTillCancel;
                    break;
                case api::TimeInForce::Ioc:
                    params.time_in_force = TimeInForce::ImmediateOrCancel;
                    break;
                case api::TimeInForce::Fok:
                    params.time_in_force = TimeInForce::FillOrKill;
                    break;
                case api::TimeInForce::Gtx:
                case api::TimeInForce::Rpi:
                    params.time_in_force = TimeInForce::GoodTillCancel;
                    params.post_only = limit;
                    break;
                case api::TimeInForce::Otc:
                    return std::unexpected(ExecutionSkip::unsupported);
            }
            // A market order goes at once, whatever Binance names its time in force.
            if (!limit) {
                params.time_in_force = TimeInForce::ImmediateOrCancel;
                params.post_only = false;
            }
            return params;
        }

        // A fill of `size` at `at`, charged `commission` in `asset`, of the order `id`.
        [[nodiscard]]
        std::expected<OrderFilled, ExecutionSkip> fill_of(const Instrument& instrument, const Currencies& currencies, const ClientOrderId& id,
                                                          const std::uint64_t order_id, const std::uint64_t trade_id, const api::Side order_side,
                                                          const Decimal size, const Decimal at, const std::optional<Decimal> commission,
                                                          const std::string_view asset, const bool maker, const VenueTime ts_venue, const LocalTime ts_local) {
            const InstrumentSpec& spec = spec_of(instrument);
            char order_text[24];
            char trade_text[24];
            const auto venue_id = VenueOrderId::from(text_of(order_id, order_text));
            const auto trade = TradeId::from(text_of(trade_id, trade_text));
            const auto filled = quantity(spec, size);
            const auto fill_price = price(spec, at);
            if (!venue_id || !trade || !filled || filled->raw() == 0 || !fill_price) {
                return std::unexpected(ExecutionSkip::invalid);
            }
            const auto fee_currency = asset.empty() ? std::optional(settlement_of(instrument)) : currency_named(instrument, currencies, asset);
            if (!fee_currency) {
                return std::unexpected(ExecutionSkip::invalid);
            }
            return OrderFilled{
                .client_order_id = id,
                .venue_order_id = *venue_id,
                .instrument_id = spec.id(),
                .trade_id = *trade,
                .side = side(order_side),
                .last_quantity = *filled,
                .last_price = *fill_price,
                .liquidity_side = maker ? LiquiditySide::Maker : LiquiditySide::Taker,
                .commission = commission ? to_money(*commission) : Money(0, fee_currency->precision()),
                .commission_currency = *fee_currency,
                .ts_venue = ts_venue,
                .ts_local = ts_local,
            };
        }

        // A one-way position of `amount`, below zero when short.
        [[nodiscard]]
        std::expected<PositionSnapshot, ExecutionSkip> snapshot_of(const InstrumentSpec& spec, const api::PositionSide position_side, const Decimal amount,
                                                                   const Decimal entry_price, const std::optional<VenueTime> ts_venue,
                                                                   const LocalTime ts_local) {
            if (position_side != api::PositionSide::Both) {
                return std::unexpected(ExecutionSkip::unsupported);
            }
            const Decimal held(amount.raw() < 0 ? -amount.raw() : amount.raw(), amount.precision());
            const auto size = quantity(spec, held);
            if (!size) {
                return std::unexpected(ExecutionSkip::invalid);
            }
            const bool flat = size->raw() == 0;
            const auto entry = exact_price(entry_price);
            if (!flat && !entry) {
                return std::unexpected(ExecutionSkip::invalid);
            }
            return PositionSnapshot{
                .instrument_id = spec.id(),
                .side = flat ? PositionSide::Flat : amount.raw() > 0 ? PositionSide::Long : PositionSide::Short,
                .quantity = *size,
                .entry_price = flat ? std::nullopt : entry,
                .ts_venue = ts_venue,
                .ts_local = ts_local,
            };
        }
    }

    std::optional<ClientOrderId> client_order_id(const api::OrderUpdate& order) {
        return id_of(order.client_order_id, order.order_id);
    }

    std::optional<ClientOrderId> client_order_id(const api::Order& order) {
        return id_of(order.client_order_id, order.order_id);
    }

    std::optional<VenueOrderId> venue_order_id(const std::uint64_t order_id) {
        char buffer[24];
        return VenueOrderId::from(text_of(order_id, buffer));
    }

    std::expected<OrderParams, ExecutionSkip> to_order_params(const InstrumentSpec& spec, const api::OrderUpdate& order) {
        return params_of(spec, {
            .client_id = order.client_order_id,
            .order_id = order.order_id,
            .side = order.side,
            .type = order.original_type.value_or(order.order_type),
            .time_in_force = order.time_in_force,
            .quantity = order.quantity,
            .price = order.price,
            .stop_price = order.stop_price,
            .reduce_only = order.reduce_only,
            .close_position = order.close_position,
            .position_side = order.position_side,
        });
    }

    std::expected<OrderParams, ExecutionSkip> to_order_params(const InstrumentSpec& spec, const api::Order& order) {
        return params_of(spec, {
            .client_id = order.client_order_id,
            .order_id = order.order_id,
            .side = order.side,
            .type = order.type,
            .time_in_force = order.time_in_force,
            .quantity = order.quantity,
            .price = order.price,
            .stop_price = order.stop_price,
            .reduce_only = order.reduce_only,
            .close_position = order.close_position,
            .position_side = order.position_side,
        });
    }

    std::expected<OrderFilled, ExecutionSkip> to_fill(const Instrument& instrument, const Currencies& currencies, const api::OrderUpdate& order,
                                                      const LocalTime ts_local) {
        if (order.execution_type != api::ExecutionType::Trade || order.last_filled_quantity.raw() == 0) {
            return std::unexpected(ExecutionSkip::no_fill);
        }
        const auto id = client_order_id(order);
        if (!id) {
            return std::unexpected(ExecutionSkip::invalid);
        }
        return fill_of(instrument, currencies, *id, order.order_id, order.trade_id, order.side, order.last_filled_quantity, order.last_filled_price,
                       order.commission, order.commission_asset, order.maker, order.trade_time, ts_local);
    }

    std::expected<OrderFilled, ExecutionSkip> to_fill(const Instrument& instrument, const Currencies& currencies, const api::AccountTrade& trade,
                                                      const ClientOrderId& id, const LocalTime ts_local) {
        return fill_of(instrument, currencies, id, trade.order_id, trade.id, trade.side, trade.quantity, trade.price, trade.commission, trade.commission_asset,
                       trade.maker, trade.time, ts_local);
    }

    std::expected<PositionSnapshot, ExecutionSkip> to_position_snapshot(const InstrumentSpec& spec, const api::PositionChange& position, const VenueTime ts_venue,
                                                                        const LocalTime ts_local) {
        auto snapshot = snapshot_of(spec, position.position_side, position.amount, position.entry_price, ts_venue, ts_local);
        if (snapshot) {
            snapshot->unrealized_pnl = money(position.unrealized_profit);
        }
        return snapshot;
    }

    std::expected<PositionSnapshot, ExecutionSkip> to_position_snapshot(const InstrumentSpec& spec, const api::PositionRisk& position, const LocalTime ts_local) {
        const auto ts_venue = position.update_time.count() != 0 ? std::optional<VenueTime>(position.update_time) : std::nullopt;
        auto snapshot = snapshot_of(spec, position.position_side, position.amount, position.entry_price, ts_venue, ts_local);
        if (snapshot) {
            snapshot->mark_price = exact_price(position.mark_price);
            snapshot->liquidation_price = exact_price(position.liquidation_price);
            snapshot->unrealized_pnl = money(position.unrealized_profit);
        }
        return snapshot;
    }

    std::expected<FundingPayment, ExecutionSkip> to_funding_payment(const Instrument& instrument, const Currencies& currencies, const api::Income& income,
                                                                   const LocalTime ts_local) {
        if (income.income_type != FUNDING_FEE || !std::holds_alternative<CryptoPerpetual>(instrument)) {
            return std::unexpected(ExecutionSkip::unsupported);
        }
        const auto currency = income.asset.empty() ? std::nullopt : currency_named(instrument, currencies, income.asset);
        if (!currency) {
            return std::unexpected(ExecutionSkip::invalid);
        }
        return FundingPayment{
            .instrument_id = spec_of(instrument).id(),
            .currency = *currency,
            .amount = to_money(income.income),
            .rate = std::nullopt,
            .mark_price = std::nullopt,
            .ts_venue = income.time,
            .ts_local = ts_local,
        };
    }
}
