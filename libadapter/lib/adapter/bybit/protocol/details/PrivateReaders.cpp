#include <optional>

#include "adapter/bybit/protocol/details/Readers.h"

namespace scoof::bybit::details {
    namespace {
        void read_coin_balance(Fields& fields, Object& coin, CoinBalance& out) {
            out.coin = fields.string(coin, "coin");
            out.equity = fields.optional_decimal(coin, "equity");
            out.usd_value = fields.optional_decimal(coin, "usdValue");
            out.wallet_balance = fields.optional_decimal(coin, "walletBalance");
            out.borrow_amount = fields.optional_decimal(coin, "borrowAmount");
            out.accrued_interest = fields.optional_decimal(coin, "accruedInterest");
            out.total_order_im = fields.optional_decimal(coin, "totalOrderIM");
            out.total_position_im = fields.optional_decimal(coin, "totalPositionIM");
            out.total_position_mm = fields.optional_decimal(coin, "totalPositionMM");
            out.unrealised_pnl = fields.optional_decimal(coin, "unrealisedPnl");
            out.cum_realised_pnl = fields.optional_decimal(coin, "cumRealisedPnl");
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
            out.cancel_type = fields.optional_string(item, "cancelType");
            out.price = fields.optional_decimal(item, "price");
            out.qty = fields.decimal(item, "qty");
            out.time_in_force = fields.enumeration<TimeInForce>(item, "timeInForce");
            out.status = fields.enumeration<OrderStatus>(item, "orderStatus");
            out.order_link_id = fields.optional_string(item, "orderLinkId");
            out.reduce_only = fields.optional_bool(item, "reduceOnly", false);
            out.leaves_qty = fields.optional_decimal(item, "leavesQty");
            out.cum_exec_qty = fields.optional_decimal(item, "cumExecQty");
            out.cum_exec_value = fields.optional_decimal(item, "cumExecValue");
            out.avg_price = fields.optional_decimal(item, "avgPrice");
            out.position_idx = static_cast<int>(fields.optional_integer(item, "positionIdx").value_or(0));
            out.cum_exec_fee = fields.optional_decimal(item, "cumExecFee");
            out.created_time = fields.time(item, "createdTime");
            out.updated_time = fields.time(item, "updatedTime");
            out.reject_reason = fields.optional_string(item, "rejectReason");
            out.stop_order_type = fields.optional_string(item, "stopOrderType");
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
            out.exec_value = fields.optional_decimal(item, "execValue");
            out.is_maker = fields.boolean(item, "isMaker");
            out.fee_rate = fields.optional_decimal(item, "feeRate");
            out.mark_price = fields.optional_decimal(item, "markPrice");
            out.index_price = fields.optional_decimal(item, "indexPrice");
            out.leaves_qty = fields.optional_decimal(item, "leavesQty");
            out.order_id = fields.string(item, "orderId");
            out.order_link_id = fields.optional_string(item, "orderLinkId");
            out.order_price = fields.optional_decimal(item, "orderPrice");
            out.order_qty = fields.optional_decimal(item, "orderQty");
            out.order_type = fields.optional_enum<OrderType>(item, "orderType");
            out.side = fields.enumeration<Side>(item, "side");
            out.exec_time = fields.time(item, "execTime");
            out.closed_size = fields.optional_decimal(item, "closedSize");
            out.seq = fields.optional_count(item, "seq");
            out.exec_pnl = fields.optional_decimal(item, "execPnl");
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
            out.leverage = fields.optional_decimal(item, "leverage");
            out.position_value = fields.optional_decimal(item, "positionValue");
            out.mark_price = fields.optional_decimal(item, "markPrice");
            out.position_im = fields.optional_decimal(item, "positionIM");
            out.position_mm = fields.optional_decimal(item, "positionMM");
            out.take_profit = fields.optional_decimal(item, "takeProfit");
            out.stop_loss = fields.optional_decimal(item, "stopLoss");
            out.unrealised_pnl = fields.optional_decimal(item, "unrealisedPnl");
            out.cum_realised_pnl = fields.optional_decimal(item, "cumRealisedPnl");
            out.cur_realised_pnl = fields.optional_decimal(item, "curRealisedPnl");
            out.created_time = fields.optional_time(item, "createdTime");
            out.updated_time = fields.optional_time(item, "updatedTime");
            out.liq_price = fields.optional_decimal(item, "liqPrice");
            out.bust_price = fields.optional_decimal(item, "bustPrice");
            out.category = category_of(fields, item, category);
            out.position_status = fields.optional_string(item, "positionStatus");
            out.seq = fields.optional_count(item, "seq");
        }
    }

    void read_position(Fields& fields, Object& item, Position& out) {
        read_position_of(fields, item, out, std::nullopt);
    }

    void read_rest_position(Fields& fields, Object& item, Position& out, const Category category) {
        read_position_of(fields, item, out, category);
    }

    void read_wallet(Fields& fields, Object& item, Wallet& out) {
        out.account_im_rate = fields.optional_decimal(item, "accountIMRate");
        out.account_mm_rate = fields.optional_decimal(item, "accountMMRate");
        out.total_equity = fields.optional_decimal(item, "totalEquity");
        out.total_wallet_balance = fields.optional_decimal(item, "totalWalletBalance");
        out.total_margin_balance = fields.optional_decimal(item, "totalMarginBalance");
        out.total_available_balance = fields.optional_decimal(item, "totalAvailableBalance");
        out.total_perp_upl = fields.optional_decimal(item, "totalPerpUPL");
        out.total_initial_margin = fields.optional_decimal(item, "totalInitialMargin");
        out.total_maintenance_margin = fields.optional_decimal(item, "totalMaintenanceMargin");
        out.account_type = fields.string(item, "accountType");

        if (const auto coins = item.find("coin")) {
            const dom::array items = fields.array(*coins, "coin");
            if (!fields.failed()) {
                fields.objects(items, "coin", out.coins, read_coin_balance);
            }
        }
    }
}
