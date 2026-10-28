#include "OrderConverter.h"

#include <format>
#include <limits>
#include <optional>

#include "adapter/common/details/Decimals.h"

namespace scoof::live::bybit::details {
    namespace {
        namespace api = scoof::bybit;
        using adapter::details::Decimal;

        constexpr std::size_t MAX_ORDER_LINK_ID = 36;

        Decimal decimal(const Price<>& price) noexcept {
            return Decimal(price.raw(), price.precision());
        }

        std::optional<Decimal> decimal(const Quantity<> quantity) noexcept {
            if (quantity.raw() > static_cast<FixedValue>(std::numeric_limits<SignedFixedValue>::max())) {
                return std::nullopt;
            }
            return Decimal(static_cast<SignedFixedValue>(quantity.raw()), quantity.precision());
        }

        api::TimeInForce time_in_force(const Order& order) noexcept {
            if (order.post_only()) {
                return api::TimeInForce::PostOnly; // only ever good till canceled
            }
            switch (order.time_in_force()) {
                case TimeInForce::GoodTillCancel:
                    return api::TimeInForce::GTC;
                case TimeInForce::ImmediateOrCancel:
                    return api::TimeInForce::IOC;
                case TimeInForce::FillOrKill:
                    return api::TimeInForce::FOK;
            }
            return api::TimeInForce::GTC;
        }
    }

    bool valid_order_link_id(const std::string_view id) noexcept {
        if (id.empty() || id.size() > MAX_ORDER_LINK_ID) {
            return false;
        }
        for (const char c: id) {
            if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '-' || c == '_')) {
                return false;
            }
        }
        return true;
    }

    std::expected<api::PlaceOrder, OrderConversionError> to_place_order(const adapter::bybit::BybitSymbol& symbol, const Order& order) {
        if (symbol.category == api::Category::Option) {
            return std::unexpected(OrderConversionError{OrderConversionErrc::unsupported_instrument, "Bybit's options are not traded by this client"});
        }
        const std::string_view id = order.client_order_id().value();
        if (!valid_order_link_id(id)) {
            return std::unexpected(OrderConversionError{OrderConversionErrc::invalid_client_order_id, std::format("Bybit takes order link ids of 1 to 36 letters, digits, '-' and '_', not '{}'", id)});
        }
        const auto qty = decimal(order.quantity());
        if (!qty) {
            return std::unexpected(OrderConversionError{OrderConversionErrc::invalid_quantity, std::format("{} is too large a quantity", order.quantity())});
        }
        const bool spot = symbol.category == api::Category::Spot;
        const bool stop = has_trigger(order.type());
        if (stop && spot) {
            return std::unexpected(OrderConversionError{OrderConversionErrc::unsupported_order, "Bybit's spot conditional orders are not placed by this client"});
        }

        api::PlaceOrder request{
            .category = symbol.category,
            .symbol = symbol.symbol,
            .side = order.side() == OrderSide::Buy ? api::Side::Buy : api::Side::Sell,
            .order_type = has_price(order.type()) ? api::OrderType::Limit : api::OrderType::Market,
            .qty = *qty,
            .order_link_id = id,
            // Bybit's reduceOnly is for contracts; a spot order sells what is held regardless.
            .reduce_only = order.reduce_only() && !spot,
        };
        if (has_price(order.type())) {
            if (!order.price()) {
                return std::unexpected(OrderConversionError{OrderConversionErrc::missing_price, "a limit order needs a price"});
            }
            request.price = decimal(*order.price());
            request.time_in_force = time_in_force(order);
        } else if (spot) {
            request.market_unit = api::MarketUnit::BaseCoin;
        }
        if (stop) {
            if (!order.trigger_price()) {
                return std::unexpected(OrderConversionError{OrderConversionErrc::missing_price, "a stop order needs a trigger price"});
            }
            // As the model's stops trigger: a buy once the market rises to it, a sell once it falls.
            request.trigger_price = decimal(*order.trigger_price());
            request.trigger_direction = order.side() == OrderSide::Buy ? api::TriggerDirection::Rise : api::TriggerDirection::Fall;
        }
        return request;
    }

    std::expected<api::AmendOrder, OrderConversionError> to_amend_order(const adapter::bybit::BybitSymbol& symbol, const Order& order, const ModifyOrder& command) {
        if (!command.quantity && !command.price && !command.trigger_price) {
            return std::unexpected(OrderConversionError{OrderConversionErrc::nothing_to_amend, "nothing to amend"});
        }
        if (command.trigger_price && !has_trigger(order.type())) {
            return std::unexpected(OrderConversionError{OrderConversionErrc::unsupported_order, "the order has no trigger price to amend"});
        }
        api::AmendOrder request{.category = symbol.category, .symbol = symbol.symbol, .order_link_id = order.client_order_id().value()};
        if (command.quantity) {
            request.qty = decimal(*command.quantity);
            if (!request.qty) {
                return std::unexpected(OrderConversionError{OrderConversionErrc::invalid_quantity, std::format("{} is too large a quantity", *command.quantity)});
            }
        }
        if (command.price) {
            request.price = decimal(*command.price);
        }
        if (command.trigger_price) {
            request.trigger_price = decimal(*command.trigger_price);
        }
        return request;
    }
}
