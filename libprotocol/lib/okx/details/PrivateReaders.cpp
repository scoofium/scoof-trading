#include "okx/details/Readers.h"

namespace scoof::okx::details {
    // Prices and sizes are read exactly; computed values, such as averages, fees and the
    // account's valuations, rounded to fit, as OKX writes them to more digits than a Decimal holds.

    void read_order(Fields& fields, Object& item, Order& out) {
        out.inst_type = fields.enumeration<InstType>(item, "instType");
        out.inst_id = fields.string(item, "instId");
        out.ord_id = fields.string(item, "ordId");
        out.cl_ord_id = fields.optional_string(item, "clOrdId");
        out.price = fields.optional_decimal(item, "px");
        out.size = fields.decimal(item, "sz");
        out.ord_type = fields.enumeration<OrderType>(item, "ordType");
        out.side = fields.enumeration<Side>(item, "side");
        out.pos_side = fields.optional_enum<PositionSide>(item, "posSide");
        out.td_mode = fields.enumeration<TradeMode>(item, "tdMode");
        out.fill_price = fields.optional_decimal(item, "fillPx");
        out.trade_id = fields.optional_string(item, "tradeId");
        out.fill_size = fields.optional_decimal(item, "fillSz");
        out.fill_time = fields.optional_time(item, "fillTime");
        out.fill_fee = fields.optional_rounded_decimal(item, "fillFee");
        out.fill_fee_ccy = fields.optional_string(item, "fillFeeCcy");
        out.exec_type = fields.optional_string(item, "execType");
        out.acc_fill_size = fields.decimal(item, "accFillSz");
        out.avg_price = fields.optional_rounded_decimal(item, "avgPx");
        out.state = fields.enumeration<OrderState>(item, "state");
        out.leverage = fields.optional_rounded_decimal(item, "lever");
        out.fee_ccy = fields.optional_string(item, "feeCcy");
        out.fee = fields.optional_rounded_decimal(item, "fee");
        out.pnl = fields.optional_rounded_decimal(item, "pnl");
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
        out.updated_time = fields.time(item, "uTime");
        out.total_equity = fields.optional_rounded_decimal(item, "totalEq");
        out.isolated_equity = fields.optional_rounded_decimal(item, "isoEq");
        out.adjusted_equity = fields.optional_rounded_decimal(item, "adjEq");
        out.order_frozen = fields.optional_rounded_decimal(item, "ordFroz");
        out.imr = fields.optional_rounded_decimal(item, "imr");
        out.mmr = fields.optional_rounded_decimal(item, "mmr");
        out.margin_ratio = fields.optional_rounded_decimal(item, "mgnRatio");
        out.notional_usd = fields.optional_rounded_decimal(item, "notionalUsd");

        const dom::array details = fields.array(item, "details");
        if (fields.failed()) {
            return;
        }
        out.details.reserve(details.size());
        for (const dom::element element: details) {
            const dom::object raw_balance = fields.object(element, "details");
            if (fields.failed()) {
                return;
            }
            // In OKX's order, which is alphabetical.
            Object balance(raw_balance);
            Balance& b = out.details.emplace_back();
            b.available_balance = fields.optional_rounded_decimal(balance, "availBal");
            b.available_equity = fields.optional_rounded_decimal(balance, "availEq");
            b.cash_balance = fields.optional_rounded_decimal(balance, "cashBal");
            b.ccy = fields.string(balance, "ccy");
            b.equity = fields.optional_rounded_decimal(balance, "eq");
            b.equity_usd = fields.optional_rounded_decimal(balance, "eqUsd");
            b.frozen_balance = fields.optional_rounded_decimal(balance, "frozenBal");
            b.liability = fields.optional_rounded_decimal(balance, "liab");
            b.order_frozen = fields.optional_rounded_decimal(balance, "ordFrozen");
            b.updated_time = fields.time(balance, "uTime");
            b.upl = fields.optional_rounded_decimal(balance, "upl");
        }
    }

    void read_position(Fields& fields, Object& item, Position& out) {
        // In OKX's order, which is mostly alphabetical.
        out.available_pos = fields.optional_decimal(item, "availPos");
        out.avg_price = fields.optional_rounded_decimal(item, "avgPx");
        out.created_time = fields.time(item, "cTime");
        out.ccy = fields.optional_string(item, "ccy");
        out.imr = fields.optional_rounded_decimal(item, "imr");
        out.inst_id = fields.string(item, "instId");
        out.inst_type = fields.enumeration<InstType>(item, "instType");
        out.leverage = fields.optional_rounded_decimal(item, "lever");
        out.liq_price = fields.optional_rounded_decimal(item, "liqPx");
        out.mark_price = fields.optional_rounded_decimal(item, "markPx");
        out.margin = fields.optional_rounded_decimal(item, "margin");
        out.margin_mode = fields.enumeration<MarginMode>(item, "mgnMode");
        out.margin_ratio = fields.optional_rounded_decimal(item, "mgnRatio");
        out.mmr = fields.optional_rounded_decimal(item, "mmr");
        out.notional_usd = fields.optional_rounded_decimal(item, "notionalUsd");
        out.pos = fields.decimal(item, "pos");
        out.pos_id = fields.string(item, "posId");
        out.pos_side = fields.enumeration<PositionSide>(item, "posSide");
        out.updated_time = fields.time(item, "uTime");
        out.upl = fields.optional_rounded_decimal(item, "upl");
        out.upl_ratio = fields.optional_rounded_decimal(item, "uplRatio");
    }
}
