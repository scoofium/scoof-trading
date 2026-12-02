#include "adapter/binance/protocol/details/Readers.h"

namespace scoof::binance::details {
    namespace {
        // The enumerator of `key`, or nothing when it is absent or one the parser does not
        // know: for a field that does not decide what is done with the message, so that a value
        // Binance adds does not make the whole message unreadable.
        template<protocol::NamedEnum E>
        [[nodiscard]]
        std::optional<E> lenient_enum(Fields& fields, Object& object, const std::string_view key) {
            const auto text = fields.optional_view(object, key);
            return text ? parse<E>(*text) : std::nullopt;
        }

        void read_balance_change(Fields& fields, Object& item, BalanceChange& out) {
            out.asset = fields.string(item, "a");
            out.wallet_balance = fields.decimal(item, "wb");
            out.cross_wallet_balance = fields.decimal(item, "cw");
            out.balance_change = fields.decimal(item, "bc");
        }

        void read_position_change(Fields& fields, Object& item, PositionChange& out) {
            out.symbol = fields.string(item, "s");
            out.amount = fields.decimal(item, "pa");
            out.entry_price = fields.decimal(item, "ep");
            out.breakeven_price = fields.optional_decimal(item, "bep");
            out.accumulated_realized = fields.optional_decimal(item, "cr");
            out.unrealized_profit = fields.optional_decimal(item, "up");
            out.margin_type = fields.optional_string(item, "mt");
            out.position_side = fields.enumeration<PositionSide>(item, "ps");
        }
    }

    void read_order_update(Fields& fields, Object& message, OrderUpdate& out) {
        out.event_time = fields.time(message, "E");
        out.transaction_time = fields.time(message, "T");
        const auto raw_order = fields.require_object(message, "o");
        if (!raw_order) {
            return;
        }
        Object order(*raw_order);
        out.symbol = fields.string(order, "s");
        out.client_order_id = fields.string(order, "c");
        out.side = fields.enumeration<Side>(order, "S");
        out.order_type = fields.enumeration<OrderType>(order, "o");
        out.time_in_force = lenient_enum<TimeInForce>(fields, order, "f");
        out.quantity = fields.decimal(order, "q");
        out.price = fields.decimal(order, "p");
        out.average_price = fields.decimal(order, "ap");
        out.stop_price = fields.optional_decimal(order, "sp").value_or(protocol::Decimal(0, 0));
        out.execution_type = fields.enumeration<ExecutionType>(order, "x");
        out.status = fields.enumeration<OrderStatus>(order, "X");
        out.order_id = fields.number<std::uint64_t>(order, "i");
        out.last_filled_quantity = fields.decimal(order, "l");
        out.filled_quantity = fields.decimal(order, "z");
        out.last_filled_price = fields.decimal(order, "L");
        out.commission_asset = fields.optional_string(order, "N");
        out.commission = fields.optional_decimal(order, "n");
        out.trade_time = fields.time(order, "T");
        out.trade_id = fields.optional_count(order, "t");
        out.maker = fields.optional_bool(order, "m", false);
        out.reduce_only = fields.optional_bool(order, "R", false);
        out.original_type = lenient_enum<OrderType>(fields, order, "ot");
        out.position_side = fields.enumeration<PositionSide>(order, "ps");
        out.close_position = fields.optional_bool(order, "cp", false);
        out.realized_profit = fields.optional_decimal(order, "rp");
    }

    void read_account_update(Fields& fields, Object& message, AccountUpdate& out) {
        out.event_time = fields.time(message, "E");
        out.transaction_time = fields.time(message, "T");
        const auto raw_account = fields.require_object(message, "a");
        if (!raw_account) {
            return;
        }
        Object account(*raw_account);
        out.reason = fields.string(account, "m");
        fields.objects(account, "B", out.balances, read_balance_change);
        // Absent of a funding fee of a cross position.
        if (const auto element = account.find("P")) {
            const dom::array positions = fields.array(*element, "P");
            if (!fields.failed()) {
                fields.objects(positions, "P", out.positions, read_position_change);
            }
        }
    }

    void read_listen_key_expired(Fields& fields, Object& message, ListenKeyExpired& out) {
        out.event_time = fields.time(message, "E");
        out.listen_key = fields.optional_string(message, "listenKey");
    }
}
