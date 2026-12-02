#include "OrderConverter.h"

#include <format>
#include <optional>

#include "adapter/common/details/Decimals.h"
#include "tools/decimal/FixedCast.h"

namespace scoof::live::binance::details {
    namespace {
        namespace api = scoof::binance;
        using adapter::details::Decimal;

        constexpr std::size_t MAX_CLIENT_ORDER_ID = 36;

        Decimal decimal(const Price& price) noexcept {
            return fixed_cast<Decimal>(price);
        }

        [[nodiscard]]
        std::optional<Decimal> decimal(const Quantity quantity) noexcept {
            return checked_fixed_cast<Decimal>(quantity);
        }

        api::TimeInForce time_in_force(const Order& order) noexcept {
            if (order.post_only()) {
                return api::TimeInForce::Gtx; // only ever good till canceled
            }
            switch (order.time_in_force()) {
                case TimeInForce::GoodTillCancel:
                    return api::TimeInForce::Gtc;
                case TimeInForce::ImmediateOrCancel:
                    return api::TimeInForce::Ioc;
                case TimeInForce::FillOrKill:
                    return api::TimeInForce::Fok;
            }
            return api::TimeInForce::Gtc;
        }

        api::OrderType type_of(const Order& order) noexcept {
            const bool priced = has_price(order.type());
            if (has_trigger(order.type())) {
                return priced ? api::OrderType::Stop : api::OrderType::StopMarket;
            }
            return priced ? api::OrderType::Limit : api::OrderType::Market;
        }
    }

    bool valid_client_order_id(const std::string_view id) noexcept {
        if (id.empty() || id.size() > MAX_CLIENT_ORDER_ID) {
            return false;
        }
        for (const char c: id) {
            const bool alnum = (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
            if (!alnum && c != '.' && c != ':' && c != '/' && c != '_' && c != '-') {
                return false;
            }
        }
        return true;
    }

    std::expected<api::PlaceOrder, OrderConversionError> to_place_order(const std::string_view symbol, const Order& order) {
        const std::string_view id = order.client_order_id().value();
        if (!valid_client_order_id(id)) {
            return std::unexpected(OrderConversionError{OrderConversionErrc::invalid_client_order_id,
                                                        std::format("Binance takes client order ids of 1 to 36 letters, digits and \".:/_-\", not '{}'", id)});
        }
        const auto quantity = decimal(order.quantity());
        if (!quantity) {
            return std::unexpected(OrderConversionError{OrderConversionErrc::invalid_quantity, std::format("{} is too large a quantity", order.quantity())});
        }
        api::PlaceOrder request{
            .symbol = symbol,
            .side = order.side() == OrderSide::Buy ? api::Side::Buy : api::Side::Sell,
            .type = type_of(order),
            .quantity = *quantity,
            .new_client_order_id = id,
            .reduce_only = order.reduce_only(),
        };
        if (has_price(order.type())) {
            if (!order.price()) {
                return std::unexpected(OrderConversionError{OrderConversionErrc::missing_price, "a limit order needs a price"});
            }
            request.price = decimal(*order.price());
            request.time_in_force = time_in_force(order);
        }
        if (has_trigger(order.type())) {
            if (!order.trigger_price()) {
                return std::unexpected(OrderConversionError{OrderConversionErrc::missing_price, "a stop order needs a trigger price"});
            }
            request.stop_price = decimal(*order.trigger_price());
        }
        return request;
    }

    std::expected<api::ModifyOrder, OrderConversionError> to_modify_order(const std::string_view symbol, const Order& order, const ModifyOrder& command) {
        if (!command.quantity && !command.price && !command.trigger_price) {
            return std::unexpected(OrderConversionError{OrderConversionErrc::nothing_to_amend, "nothing to amend"});
        }
        if (order.type() != OrderType::Limit || command.trigger_price) {
            return std::unexpected(OrderConversionError{OrderConversionErrc::unsupported_order, "Binance modifies only limit orders, and only their size and price"});
        }
        const auto price = command.price ? command.price : order.price();
        if (!price) {
            return std::unexpected(OrderConversionError{OrderConversionErrc::missing_price, "a limit order needs a price"});
        }
        const Quantity size = command.quantity.value_or(order.quantity());
        const auto quantity = decimal(size);
        if (!quantity) {
            return std::unexpected(OrderConversionError{OrderConversionErrc::invalid_quantity, std::format("{} is too large a quantity", size)});
        }
        return api::ModifyOrder{
            .symbol = symbol,
            .orig_client_order_id = order.client_order_id().value(),
            .side = order.side() == OrderSide::Buy ? api::Side::Buy : api::Side::Sell,
            .quantity = *quantity,
            .price = decimal(*price),
        };
    }
}
