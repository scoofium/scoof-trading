#include "adapter/bybit/protocol/details/RestReaders.h"

#include "adapter/bybit/protocol/details/Readers.h"

#include <charconv>
#include <chrono>
#include <cstdint>
#include <string_view>

namespace scoof::bybit::details {
    namespace dom = simdjson::dom;
    using protocol::ParseErrc;

    namespace {
        // The fields are read in the order Bybit writes them for linear contracts, the longest
        // list; the other categories have fewer and in other orders, which only costs a little.
        void read_instrument(Fields& fields, Object& item, InstrumentInfo& out) {
            out.symbol = fields.string(item, "symbol");
            out.contract_type = fields.optional_enum<ContractType>(item, "contractType");
            out.status = fields.enumeration<InstrumentStatus>(item, "status");
            out.base_coin = fields.string(item, "baseCoin");
            out.quote_coin = fields.string(item, "quoteCoin");

            if (const auto raw_price = fields.require_object(item, "priceFilter")) {
                Object price(*raw_price);
                out.tick_size = fields.decimal(price, "tickSize");
            }

            if (const auto raw_lot = fields.require_object(item, "lotSizeFilter")) {
                Object lot(*raw_lot);
                out.max_order_qty = fields.decimal(lot, "maxOrderQty");
                out.min_order_qty = fields.decimal(lot, "minOrderQty");
                // Spot names the step basePrecision, and the least order value minOrderAmt.
                if (const auto step = fields.optional_decimal(lot, "qtyStep")) {
                    out.qty_step = *step;
                } else {
                    out.qty_step = fields.decimal(lot, "basePrecision");
                }
                // Linear and inverse name a market order's maximum maxMktOrderQty, spot maxMarketOrderQty.
                out.max_market_order_qty = fields.optional_decimal(lot, "maxMktOrderQty");
                if (!out.max_market_order_qty) {
                    out.max_market_order_qty = fields.optional_decimal(lot, "maxMarketOrderQty");
                }
                out.min_notional = fields.optional_decimal(lot, "minNotionalValue");
                if (!out.min_notional) {
                    out.min_notional = fields.optional_decimal(lot, "minOrderAmt");
                }
            }

            out.settle_coin = fields.optional_string(item, "settleCoin");
        }

        // [startTime, open, high, low, close, volume, turnover], all strings.
        void read_historical_kline(Fields& fields, const dom::element item, HistoricalKline& out) {
            dom::array entries;
            std::string_view text[7];
            if (item.get_array().get(entries) != simdjson::SUCCESS || entries.size() != 7) {
                return fields.fail(ParseErrc::invalid_field, "list");
            }
            for (std::size_t i = 0; i < 7; ++i) {
                if (entries.at(i).get_string().get(text[i]) != simdjson::SUCCESS) {
                    return fields.fail(ParseErrc::invalid_field, "list");
                }
            }
            std::int64_t start = 0;
            const char* const end = text[0].data() + text[0].size();
            if (std::from_chars(text[0].data(), end, start).ptr != end || text[0].empty()) {
                return fields.fail(ParseErrc::invalid_field, "list");
            }
            out.start = std::chrono::milliseconds(start);
            out.open = fields.decimal_of(text[1], "list");
            out.high = fields.decimal_of(text[2], "list");
            out.low = fields.decimal_of(text[3], "list");
            out.close = fields.decimal_of(text[4], "list");
            out.volume = fields.rounded_decimal_of(text[5], "list");
        }

        // As the publicTrade topic's, under the REST API's names.
        void read_recent_trade(Fields& fields, Object& item, PublicTrade& out) {
            out.trade_id = fields.string(item, "execId");
            out.symbol = fields.string(item, "symbol");
            out.price = fields.decimal(item, "price");
            out.size = fields.decimal(item, "size");
            out.side = fields.enumeration<Side>(item, "side");
            out.time = fields.time(item, "time");
        }
    }

    void read_instruments(Fields& fields, Object& result, InstrumentsPage& out) {
        fields.objects(result, "list", out.instruments, read_instrument);
        out.next_page_cursor = fields.optional_string(result, "nextPageCursor");
    }

    void read_kline_history(Fields& fields, Object& result, KlineHistory& out) {
        const dom::array list = fields.array(result, "list");
        if (fields.failed()) {
            return;
        }
        out.klines.reserve(list.size());
        for (const dom::element item: list) {
            read_historical_kline(fields, item, out.klines.emplace_back());
            if (fields.failed()) {
                return;
            }
        }
    }

    void read_recent_trades(Fields& fields, Object& result, RecentTrades& out) {
        fields.objects(result, "list", out.trades, read_recent_trade);
    }

    void read_server_time(Fields& fields, Object& result, ServerTime& out) {
        out.seconds = std::chrono::seconds(fields.integer(result, "timeSecond"));
        out.nanoseconds = std::chrono::nanoseconds(fields.integer(result, "timeNano"));
    }

    void read_order_ack(Fields& fields, Object& result, OrderAck& out) {
        out.order_id = fields.string(result, "orderId");
    }

    // The category comes first, so each item, which has none, is read as of it.
    void read_orders_page(Fields& fields, Object& result, OrdersPage& out) {
        const auto category = fields.enumeration<Category>(result, "category");
        fields.objects(result, "list", out.orders, [category](Fields& item_fields, Object& item, Order& order) { read_rest_order(item_fields, item, order, category); });
        out.next_page_cursor = fields.optional_string(result, "nextPageCursor");
    }

    void read_positions_page(Fields& fields, Object& result, PositionsPage& out) {
        const auto category = fields.enumeration<Category>(result, "category");
        fields.objects(result, "list", out.positions,
                       [category](Fields& item_fields, Object& item, Position& position) { read_rest_position(item_fields, item, position, category); });
        out.next_page_cursor = fields.optional_string(result, "nextPageCursor");
    }

    void read_wallet_balance(Fields& fields, Object& result, WalletBalance& out) {
        fields.objects(result, "list", out.wallets, read_wallet);
    }

    void read_executions_page(Fields& fields, Object& result, ExecutionsPage& out) {
        const auto category = fields.enumeration<Category>(result, "category");
        fields.objects(result, "list", out.executions,
                       [category](Fields& item_fields, Object& item, Execution& execution) { read_rest_execution(item_fields, item, execution, category); });
        out.next_page_cursor = fields.optional_string(result, "nextPageCursor");
    }
}
