#include "OrderConverter.h"

#include <format>
#include <variant>

#include "adapter/common/details/Decimals.h"
#include "adapter/okx/instrument/ContractSizing.h"
#include "tools/decimal/FixedCast.h"

namespace scoof::live::okx::details {
    namespace {
        namespace api = scoof::okx;
        using adapter::details::Decimal;

        constexpr std::size_t MAX_CL_ORD_ID = 32;

        Decimal decimal(const Price& price) noexcept {
            return fixed_cast<Decimal>(price);
        }

        bool is_spot(const Instrument& instrument) noexcept {
            return std::holds_alternative<CurrencyPair>(instrument);
        }

        [[nodiscard]]
        std::expected<api::OrderType, OrderConversionError> order_type(const Order& order) {
            switch (order.type()) {
                case OrderType::Market:
                    return api::OrderType::Market;
                case OrderType::Limit:
                    break;
                case OrderType::StopMarket:
                case OrderType::StopLimit:
                    return std::unexpected(OrderConversionError{OrderConversionErrc::unsupported_order, "stop orders are OKX's algo orders, which this client does not place"});
            }
            switch (order.time_in_force()) {
                case TimeInForce::GoodTillCancel:
                    return order.post_only() ? api::OrderType::PostOnly : api::OrderType::Limit;
                case TimeInForce::ImmediateOrCancel:
                case TimeInForce::FillOrKill:
                    if (order.post_only()) {
                        return std::unexpected(OrderConversionError{OrderConversionErrc::unsupported_order, "OKX's post-only orders are good till canceled"});
                    }
                    return order.time_in_force() == TimeInForce::FillOrKill ? api::OrderType::Fok : api::OrderType::Ioc;
            }
            return std::unexpected(OrderConversionError{OrderConversionErrc::unsupported_order, "unknown time in force"});
        }

        [[nodiscard]]
        std::expected<Decimal, OrderConversionError> contracts(const Instrument& instrument, const std::string_view inst_id, const Quantity quantity) {
            const auto size = adapter::okx::contracts_of(instrument, quantity);
            if (!size) {
                return std::unexpected(OrderConversionError{OrderConversionErrc::invalid_quantity, std::format("{} is no exact number of {} contracts", quantity, inst_id)});
            }
            return *size;
        }
    }

    bool valid_cl_ord_id(const std::string_view id) noexcept {
        if (id.empty() || id.size() > MAX_CL_ORD_ID) {
            return false;
        }
        for (const char c: id) {
            if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'))) {
                return false;
            }
        }
        return true;
    }

    [[nodiscard]]
    std::expected<api::PlaceOrder, OrderConversionError> to_place_order(const Instrument& instrument, const std::string_view inst_id, const TradeModes& modes,
                                                               const Order& order) {
        const std::string_view id = order.client_order_id().value();
        if (!valid_cl_ord_id(id)) {
            return std::unexpected(OrderConversionError{OrderConversionErrc::invalid_client_order_id, std::format("OKX takes client order ids of 1 to 32 letters and digits, not '{}'", id)});
        }
        const auto type = order_type(order);
        if (!type) {
            return std::unexpected(type.error());
        }
        const auto size = contracts(instrument, inst_id, order.quantity());
        if (!size) {
            return std::unexpected(size.error());
        }
        const bool spot = is_spot(instrument);
        const api::TradeMode td_mode = spot ? modes.spot : modes.derivatives;
        api::PlaceOrder request{
            .inst_id = inst_id,
            .td_mode = td_mode,
            .cl_ord_id = id,
            .side = order.side() == OrderSide::Buy ? api::Side::Buy : api::Side::Sell,
            .ord_type = *type,
            .size = *size,
            // OKX's reduceOnly is for margin and derivatives: spot in cash mode sells only what is held.
            .reduce_only = order.reduce_only() && !(spot && td_mode == api::TradeMode::Cash),
        };
        if (*type == api::OrderType::Market) {
            if (spot) {
                request.target_currency = api::TargetCurrency::BaseCcy;
            }
        } else if (order.price()) {
            request.price = decimal(*order.price());
        } else {
            return std::unexpected(OrderConversionError{OrderConversionErrc::missing_price, "a limit order needs a price"});
        }
        return request;
    }

    [[nodiscard]]
    std::expected<api::AmendOrder, OrderConversionError> to_amend_order(const Instrument& instrument, const std::string_view inst_id, const Order& order,
                                                               const ModifyOrder& command) {
        if (command.trigger_price) {
            return std::unexpected(OrderConversionError{OrderConversionErrc::unsupported_order, "stop orders are OKX's algo orders, which this client does not amend"});
        }
        if (!command.quantity && !command.price) {
            return std::unexpected(OrderConversionError{OrderConversionErrc::nothing_to_amend, "nothing to amend"});
        }
        api::AmendOrder request{.inst_id = inst_id, .cl_ord_id = order.client_order_id().value()};
        if (command.quantity) {
            const auto size = contracts(instrument, inst_id, *command.quantity);
            if (!size) {
                return std::unexpected(size.error());
            }
            request.new_size = *size;
        }
        if (command.price) {
            request.new_price = decimal(*command.price);
        }
        return request;
    }
}
