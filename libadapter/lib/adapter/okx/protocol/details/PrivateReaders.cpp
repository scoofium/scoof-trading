#include "adapter/okx/protocol/details/Readers.h"

namespace scoof::okx::details {
    namespace {
        // In OKX's order, which is alphabetical.
        void read_balance(Fields& fields, Object& balance, Balance& out) {
            out.cash_balance = fields.optional_rounded_decimal(balance, "cashBal");
            out.ccy = fields.string(balance, "ccy");
            out.frozen_balance = fields.optional_rounded_decimal(balance, "frozenBal");
        }
    }

    // Prices and sizes are read exactly; computed values, such as averages, fees and
    // balances, rounded to fit, as OKX writes them to more digits than a Decimal holds.

    void read_order(Fields& fields, Object& item, Order& out) {
        out.inst_type = fields.enumeration<InstType>(item, "instType");
        out.inst_id = fields.string(item, "instId");
        out.ord_id = fields.string(item, "ordId");
        out.cl_ord_id = fields.optional_string(item, "clOrdId");
        out.price = fields.optional_decimal(item, "px");
        out.size = fields.decimal(item, "sz");
        out.ord_type = fields.enumeration<OrderType>(item, "ordType");
        out.side = fields.enumeration<Side>(item, "side");
        out.fill_price = fields.optional_decimal(item, "fillPx");
        out.trade_id = fields.optional_string(item, "tradeId");
        out.fill_size = fields.optional_decimal(item, "fillSz");
        out.fill_time = fields.optional_time(item, "fillTime");
        out.fill_fee = fields.optional_rounded_decimal(item, "fillFee");
        out.fill_fee_ccy = fields.optional_string(item, "fillFeeCcy");
        out.exec_type = fields.optional_string(item, "execType");
        out.state = fields.enumeration<OrderState>(item, "state");
        out.updated_time = fields.time(item, "uTime");
        out.created_time = fields.time(item, "cTime");
        // A string, "true" or "false", in this channel.
        if (const auto reduce_only = fields.optional_view(item, "reduceOnly")) {
            if (*reduce_only != "true" && *reduce_only != "false") {
                fields.fail(ParseErrc::invalid_field, "reduceOnly");
            }
            out.reduce_only = *reduce_only == "true";
        }
    }

    void read_account(Fields& fields, Object& item, Account& out) {
        fields.objects(item, "details", out.details, read_balance);
    }

    void read_position(Fields& fields, Object& item, Position& out) {
        // In OKX's order, which is mostly alphabetical.
        out.avg_price = fields.optional_rounded_decimal(item, "avgPx");
        out.inst_id = fields.string(item, "instId");
        out.inst_type = fields.enumeration<InstType>(item, "instType");
        out.liq_price = fields.optional_rounded_decimal(item, "liqPx");
        out.mark_price = fields.optional_rounded_decimal(item, "markPx");
        out.pos = fields.decimal(item, "pos");
        out.pos_side = fields.enumeration<PositionSide>(item, "posSide");
        out.updated_time = fields.time(item, "uTime");
        out.upl = fields.optional_rounded_decimal(item, "upl");
    }
}
