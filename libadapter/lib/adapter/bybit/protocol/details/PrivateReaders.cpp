#include <optional>

#include "adapter/bybit/protocol/details/Readers.h"

namespace scoof::bybit::details {
    namespace {
        void read_coin_balance(Fields& fields, Object& coin, CoinBalance& out) {
            out.coin = fields.string(coin, "coin");
            out.wallet_balance = fields.optional_decimal(coin, "walletBalance");
            out.locked = fields.optional_decimal(coin, "locked");
        }
    }

    namespace {
        // The item's category, which must be there unless `category` says what it is without.
        Category category_of(Fields& fields, Object& item, const std::optional<Category> category) noexcept {
            if (category) {
                return fields.optional_enum<Category>(item, "category").value_or(*category);
            }
            return fields.enumeration<Category>(item, "category");
        }

        void read_order_of(Fields& fields, Object& item, Order& out, const std::optional<Category> category) {
            out.symbol = fields.string(item, "symbol");
            out.order_id = fields.string(item, "orderId");
            out.side = fields.enumeration<Side>(item, "side");
            out.order_type = fields.enumeration<OrderType>(item, "orderType");
            out.price = fields.optional_decimal(item, "price");
            out.qty = fields.decimal(item, "qty");
            out.time_in_force = fields.enumeration<TimeInForce>(item, "timeInForce");
            out.status = fields.enumeration<OrderStatus>(item, "orderStatus");
            out.order_link_id = fields.optional_string(item, "orderLinkId");
            out.reduce_only = fields.optional_bool(item, "reduceOnly", false);
            out.cum_exec_qty = fields.optional_decimal(item, "cumExecQty");
            out.created_time = fields.time(item, "createdTime");
            out.updated_time = fields.time(item, "updatedTime");
            out.reject_reason = fields.optional_string(item, "rejectReason");
            out.trigger_price = fields.optional_decimal(item, "triggerPrice");
            out.category = category_of(fields, item, category);
        }
    }

    void read_order(Fields& fields, Object& item, Order& out) {
        read_order_of(fields, item, out, std::nullopt);
    }

    void read_rest_order(Fields& fields, Object& item, Order& out, const Category category) {
        read_order_of(fields, item, out, category);
    }

    namespace {
        void read_execution_of(Fields& fields, Object& item, Execution& out, const std::optional<Category> category) {
            out.category = category_of(fields, item, category);
            out.symbol = fields.string(item, "symbol");
            out.exec_fee = fields.optional_decimal(item, "execFee");
            out.exec_id = fields.string(item, "execId");
            out.exec_price = fields.decimal(item, "execPrice");
            out.exec_qty = fields.decimal(item, "execQty");
            if (const auto exec_type = fields.optional_view(item, "execType")) {
                out.exec_type = std::string(*exec_type);
            }
            out.is_maker = fields.boolean(item, "isMaker");
            out.fee_rate = fields.optional_decimal(item, "feeRate");
            out.order_id = fields.string(item, "orderId");
            out.order_link_id = fields.optional_string(item, "orderLinkId");
            out.side = fields.enumeration<Side>(item, "side");
            out.exec_time = fields.time(item, "execTime");
        }
    }

    void read_execution(Fields& fields, Object& item, Execution& out) {
        read_execution_of(fields, item, out, std::nullopt);
    }

    void read_rest_execution(Fields& fields, Object& item, Execution& out, const Category category) {
        read_execution_of(fields, item, out, category);
    }

    namespace {
        void read_position_of(Fields& fields, Object& item, Position& out, const std::optional<Category> category) {
            out.position_idx = static_cast<int>(fields.optional_integer(item, "positionIdx").value_or(0));
            out.symbol = fields.string(item, "symbol");
            out.side = fields.optional_enum<Side>(item, "side");
            out.size = fields.decimal(item, "size");
            out.entry_price = fields.optional_decimal(item, "entryPrice");
            out.mark_price = fields.optional_decimal(item, "markPrice");
            out.unrealised_pnl = fields.optional_decimal(item, "unrealisedPnl");
            out.cum_realised_pnl = fields.optional_decimal(item, "cumRealisedPnl");
            out.updated_time = fields.optional_time(item, "updatedTime");
            out.liq_price = fields.optional_decimal(item, "liqPrice");
            out.category = category_of(fields, item, category);
        }
    }

    void read_position(Fields& fields, Object& item, Position& out) {
        read_position_of(fields, item, out, std::nullopt);
    }

    void read_rest_position(Fields& fields, Object& item, Position& out, const Category category) {
        read_position_of(fields, item, out, category);
    }

    void read_wallet(Fields& fields, Object& item, Wallet& out) {

        if (const auto coins = item.find("coin")) {
            const dom::array items = fields.array(*coins, "coin");
            if (!fields.failed()) {
                fields.objects(items, "coin", out.coins, read_coin_balance);
            }
        }
    }
}
