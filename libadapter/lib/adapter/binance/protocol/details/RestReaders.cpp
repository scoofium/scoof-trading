#include "adapter/binance/protocol/details/Readers.h"

namespace scoof::binance::details {
    namespace {
        // The enumerator of `key`, or nothing when it is absent or one the parser does not know.
        template<protocol::NamedEnum E>
        [[nodiscard]]
        std::optional<E> lenient_enum(Fields& fields, Object& object, const std::string_view key) {
            const auto text = fields.optional_view(object, key);
            return text ? parse<E>(*text) : std::nullopt;
        }

        // `root` as an object, read by `read`; `what` names it if it is not one.
        template<typename T, typename Read>
        void read_object(Fields& fields, const dom::element root, const std::string_view what, T& out, Read&& read) {
            dom::object raw;
            if (root.get_object().get(raw) != simdjson::SUCCESS) {
                return fields.fail(ParseErrc::invalid_field, what);
            }
            Object object(raw);
            read(fields, object, out);
        }

        // `root` as an array of objects, each read by `read` into an element of `out`.
        template<typename T, typename Read>
        void read_array(Fields& fields, const dom::element root, const std::string_view what, std::vector<T>& out, Read&& read) {
            const dom::array items = fields.array(root, what);
            if (!fields.failed()) {
                fields.objects(items, what, out, std::forward<Read>(read));
            }
        }

        // A filter of a symbol, by its "filterType"; those the adapter has no use for are passed over.
        void read_filter(Fields& fields, Object& filter, SymbolInfo& out) {
            const std::string_view type = fields.view(filter, "filterType");
            if (type == "PRICE_FILTER") {
                out.min_price = fields.optional_decimal(filter, "minPrice");
                out.max_price = fields.optional_decimal(filter, "maxPrice");
                out.tick_size = fields.decimal(filter, "tickSize");
            } else if (type == "LOT_SIZE") {
                out.min_quantity = fields.decimal(filter, "minQty");
                out.max_quantity = fields.decimal(filter, "maxQty");
                out.step_size = fields.decimal(filter, "stepSize");
            } else if (type == "MARKET_LOT_SIZE") {
                out.max_market_quantity = fields.optional_decimal(filter, "maxQty");
            } else if (type == "MIN_NOTIONAL") {
                out.min_notional = fields.optional_decimal(filter, "notional");
            }
        }

        void read_symbol(Fields& fields, Object& item, SymbolInfo& out) {
            out.symbol = fields.string(item, "symbol");
            out.pair = fields.optional_string(item, "pair");
            out.contract_type = lenient_enum<ContractType>(fields, item, "contractType");
            out.delivery_date = fields.optional_time(item, "deliveryDate").value_or(std::chrono::milliseconds{});
            out.onboard_date = fields.optional_time(item, "onboardDate").value_or(std::chrono::milliseconds{});
            out.status = lenient_enum<ContractStatus>(fields, item, "status");
            out.base_asset = fields.string(item, "baseAsset");
            out.quote_asset = fields.string(item, "quoteAsset");
            out.margin_asset = fields.optional_string(item, "marginAsset");
            out.underlying_type = fields.optional_string(item, "underlyingType");
            const dom::array filters = fields.array(item, "filters");
            if (fields.failed()) {
                return;
            }
            for (const dom::element element: filters) {
                dom::object raw;
                if (element.get_object().get(raw) != simdjson::SUCCESS) {
                    return fields.fail(ParseErrc::invalid_field, "filters");
                }
                Object filter(raw);
                read_filter(fields, filter, out);
                if (fields.failed()) {
                    return;
                }
            }
        }

        void read_agg_trade_item(Fields& fields, Object& item, AggTrade& out) {
            out.id = fields.number<std::uint64_t>(item, "a");
            out.price = fields.decimal(item, "p");
            out.quantity = fields.decimal(item, "q");
            out.first_trade_id = fields.number<std::uint64_t>(item, "f");
            out.last_trade_id = fields.number<std::uint64_t>(item, "l");
            out.time = fields.time(item, "T");
            out.buyer_maker = fields.boolean(item, "m");
        }

        void read_order_item(Fields& fields, Object& item, Order& out) {
            out.order_id = fields.number<std::uint64_t>(item, "orderId");
            out.symbol = fields.string(item, "symbol");
            out.status = fields.enumeration<OrderStatus>(item, "status");
            out.client_order_id = fields.string(item, "clientOrderId");
            out.price = fields.decimal(item, "price");
            out.average_price = fields.optional_decimal(item, "avgPrice");
            out.quantity = fields.decimal(item, "origQty");
            out.executed_quantity = fields.decimal(item, "executedQty");
            out.time_in_force = lenient_enum<TimeInForce>(fields, item, "timeInForce");
            out.type = fields.enumeration<OrderType>(item, "type");
            out.reduce_only = fields.optional_bool(item, "reduceOnly", false);
            out.close_position = fields.optional_bool(item, "closePosition", false);
            out.side = fields.enumeration<Side>(item, "side");
            out.position_side = fields.enumeration<PositionSide>(item, "positionSide");
            out.stop_price = fields.optional_decimal(item, "stopPrice");
            out.time = fields.optional_time(item, "time");
            out.update_time = fields.optional_time(item, "updateTime").value_or(std::chrono::milliseconds{});
        }

        void read_position_risk(Fields& fields, Object& item, PositionRisk& out) {
            out.symbol = fields.string(item, "symbol");
            out.position_side = fields.enumeration<PositionSide>(item, "positionSide");
            out.amount = fields.decimal(item, "positionAmt");
            out.entry_price = fields.decimal(item, "entryPrice");
            out.breakeven_price = fields.optional_decimal(item, "breakEvenPrice");
            out.mark_price = fields.optional_decimal(item, "markPrice");
            out.unrealized_profit = fields.optional_decimal(item, "unRealizedProfit");
            out.liquidation_price = fields.optional_decimal(item, "liquidationPrice");
            out.margin_asset = fields.optional_string(item, "marginAsset");
            out.update_time = fields.optional_time(item, "updateTime").value_or(std::chrono::milliseconds{});
        }

        void read_balance(Fields& fields, Object& item, AssetBalance& out) {
            out.asset = fields.string(item, "asset");
            out.balance = fields.decimal(item, "balance");
            out.cross_wallet_balance = fields.decimal(item, "crossWalletBalance");
            out.available_balance = fields.decimal(item, "availableBalance");
            out.update_time = fields.optional_time(item, "updateTime").value_or(std::chrono::milliseconds{});
        }

        void read_income(Fields& fields, Object& item, Income& out) {
            out.symbol = fields.optional_string(item, "symbol");
            out.income_type = fields.string(item, "incomeType");
            out.income = fields.decimal(item, "income");
            out.asset = fields.string(item, "asset");
            out.time = fields.time(item, "time");
            out.tran_id = fields.number<std::uint64_t>(item, "tranId");
        }

        void read_account_trade(Fields& fields, Object& item, AccountTrade& out) {
            out.symbol = fields.string(item, "symbol");
            out.id = fields.number<std::uint64_t>(item, "id");
            out.order_id = fields.number<std::uint64_t>(item, "orderId");
            out.side = fields.enumeration<Side>(item, "side");
            out.position_side = fields.enumeration<PositionSide>(item, "positionSide");
            out.price = fields.decimal(item, "price");
            out.quantity = fields.decimal(item, "qty");
            out.commission = fields.decimal(item, "commission");
            out.commission_asset = fields.string(item, "commissionAsset");
            out.time = fields.time(item, "time");
            out.maker = fields.boolean(item, "maker");
        }

        // An element of a kline's array, a whole number or a decimal written as a string.
        [[nodiscard]]
        std::chrono::milliseconds time_at(Fields& fields, const dom::array kline, const std::size_t index) {
            std::int64_t value = 0;
            if (kline.at(index).get_int64().get(value) != simdjson::SUCCESS) {
                fields.fail(ParseErrc::invalid_field, "kline");
            }
            return std::chrono::milliseconds(value);
        }

        [[nodiscard]]
        protocol::Decimal decimal_at(Fields& fields, const dom::array kline, const std::size_t index) {
            std::string_view text;
            if (kline.at(index).get_string().get(text) != simdjson::SUCCESS) {
                fields.fail(ParseErrc::invalid_field, "kline");
                return protocol::Decimal(0, 0);
            }
            return fields.decimal_of(text, "kline");
        }
    }

    void read_exchange_info(Fields& fields, const dom::element root, ExchangeInfo& out) {
        read_object(fields, root, "exchangeInfo", out, [](Fields& f, Object& object, ExchangeInfo& info) {
            info.server_time = f.optional_time(object, "serverTime").value_or(std::chrono::milliseconds{});
            f.objects(object, "symbols", info.symbols, read_symbol);
        });
    }

    void read_book_snapshot(Fields& fields, const dom::element root, BookSnapshot& out) {
        read_object(fields, root, "depth", out, [](Fields& f, Object& object, BookSnapshot& book) {
            book.last_update_id = f.number<std::uint64_t>(object, "lastUpdateId");
            book.event_time = f.optional_time(object, "E").value_or(std::chrono::milliseconds{});
            book.time = f.optional_time(object, "T").value_or(std::chrono::milliseconds{});
            const dom::array bids = f.array(object, "bids");
            if (!f.failed()) {
                read_levels(f, bids, "bids", book.bids);
            }
            const dom::array asks = f.array(object, "asks");
            if (!f.failed()) {
                read_levels(f, asks, "asks", book.asks);
            }
        });
    }

    // Each kline an array: open time, open, high, low, close, volume, close time, then what the
    // adapter has no use for.
    void read_klines(Fields& fields, const dom::element root, KlineHistory& out) {
        const dom::array klines = fields.array(root, "klines");
        if (fields.failed()) {
            return;
        }
        out.klines.reserve(klines.size());
        for (const dom::element element: klines) {
            dom::array kline;
            if (element.get_array().get(kline) != simdjson::SUCCESS || kline.size() < 7) {
                return fields.fail(ParseErrc::invalid_field, "kline");
            }
            HistoricalKline& item = out.klines.emplace_back();
            item.start = time_at(fields, kline, 0);
            item.open = decimal_at(fields, kline, 1);
            item.high = decimal_at(fields, kline, 2);
            item.low = decimal_at(fields, kline, 3);
            item.close = decimal_at(fields, kline, 4);
            item.volume = decimal_at(fields, kline, 5);
            item.end = time_at(fields, kline, 6);
            if (fields.failed()) {
                return;
            }
        }
    }

    void read_agg_trades(Fields& fields, const dom::element root, AggTrades& out) {
        read_array(fields, root, "aggTrades", out.trades, read_agg_trade_item);
    }

    void read_server_time(Fields& fields, const dom::element root, ServerTime& out) {
        read_object(fields, root, "time", out, [](Fields& f, Object& object, ServerTime& time) { time.server_time = f.time(object, "serverTime"); });
    }

    void read_listen_key(Fields& fields, const dom::element root, ListenKey& out) {
        read_object(fields, root, "listenKey", out, [](Fields& f, Object& object, ListenKey& key) { key.listen_key = f.string(object, "listenKey"); });
    }

    void read_order(Fields& fields, const dom::element root, Order& out) {
        read_object(fields, root, "order", out, read_order_item);
    }

    void read_orders(Fields& fields, const dom::element root, Orders& out) {
        read_array(fields, root, "orders", out.orders, read_order_item);
    }

    void read_position_risks(Fields& fields, const dom::element root, PositionRisks& out) {
        read_array(fields, root, "positions", out.positions, read_position_risk);
    }

    void read_balances(Fields& fields, const dom::element root, AssetBalances& out) {
        read_array(fields, root, "balances", out.balances, read_balance);
    }

    void read_incomes(Fields& fields, const dom::element root, Incomes& out) {
        read_array(fields, root, "incomes", out.entries, read_income);
    }

    void read_account_trades(Fields& fields, const dom::element root, AccountTrades& out) {
        read_array(fields, root, "trades", out.trades, read_account_trade);
    }

    void read_position_mode(Fields& fields, const dom::element root, PositionMode& out) {
        read_object(fields, root, "positionMode", out, [](Fields& f, Object& object, PositionMode& mode) {
            mode.dual_side_position = f.boolean(object, "dualSidePosition");
        });
    }
}
