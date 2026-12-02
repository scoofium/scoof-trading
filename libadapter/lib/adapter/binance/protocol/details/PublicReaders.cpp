#include "adapter/binance/protocol/details/Readers.h"

#include "tools/Config.h"

namespace scoof::binance::details {
    // The parser's hottest loop, up to a thousand levels a side. Flattened, as with link-time
    // optimization GCC kept parse_decimal() out of line in Bybit's, which cost 5-10% on deep
    // books.
    SCOOF_FLATTEN
    void read_levels(Fields& fields, const dom::array levels, const std::string_view key, std::vector<BookLevel>& out) {
        out.reserve(levels.size());
        for (const dom::element level: levels) {
            dom::array pair;
            std::string_view price;
            std::string_view size;
            if (level.get_array().get(pair) != simdjson::SUCCESS || pair.size() != 2
                || pair.at(0).get_string().get(price) != simdjson::SUCCESS
                || pair.at(1).get_string().get(size) != simdjson::SUCCESS) {
                return fields.fail(ParseErrc::invalid_field, key);
            }
            const auto parsed_price = protocol::parse_decimal(price);
            const auto parsed_size = protocol::parse_decimal(size);
            if (!parsed_price || !parsed_size) {
                return fields.fail(ParseErrc::invalid_field, key);
            }
            out.push_back({*parsed_price, *parsed_size});
        }
    }

    void read_agg_trade(Fields& fields, Object& message, AggTrade& out) {
        out.event_time = fields.time(message, "E");
        out.symbol = fields.string(message, "s");
        out.id = fields.number<std::uint64_t>(message, "a");
        out.price = fields.decimal(message, "p");
        out.quantity = fields.decimal(message, "q");
        out.first_trade_id = fields.number<std::uint64_t>(message, "f");
        out.last_trade_id = fields.number<std::uint64_t>(message, "l");
        out.time = fields.time(message, "T");
        out.buyer_maker = fields.boolean(message, "m");
    }

    void read_book_ticker(Fields& fields, Object& message, BookTicker& out) {
        out.update_id = fields.number<std::uint64_t>(message, "u");
        out.event_time = fields.time(message, "E");
        out.time = fields.time(message, "T");
        out.symbol = fields.string(message, "s");
        out.bid_price = fields.decimal(message, "b");
        out.bid_size = fields.decimal(message, "B");
        out.ask_price = fields.decimal(message, "a");
        out.ask_size = fields.decimal(message, "A");
    }

    void read_depth_update(Fields& fields, Object& message, DepthUpdate& out) {
        out.event_time = fields.time(message, "E");
        out.time = fields.time(message, "T");
        out.symbol = fields.string(message, "s");
        out.first_update_id = fields.number<std::uint64_t>(message, "U");
        out.final_update_id = fields.number<std::uint64_t>(message, "u");
        out.previous_final_update_id = fields.optional_number<std::uint64_t>(message, "pu");
        const dom::array bids = fields.array(message, "b");
        if (!fields.failed()) {
            read_levels(fields, bids, "b", out.bids);
        }
        const dom::array asks = fields.array(message, "a");
        if (!fields.failed()) {
            read_levels(fields, asks, "a", out.asks);
        }
    }

    void read_mark_price(Fields& fields, Object& message, MarkPrice& out) {
        out.event_time = fields.time(message, "E");
        out.symbol = fields.string(message, "s");
        out.mark_price = fields.decimal(message, "p");
        out.index_price = fields.optional_decimal(message, "i");
        out.funding_rate = fields.optional_decimal(message, "r");
        // 0 for a contract without funding.
        const auto next = fields.optional_time(message, "T");
        out.next_funding_time = next && next->count() != 0 ? next : std::nullopt;
    }

    void read_force_order(Fields& fields, Object& message, ForceOrder& out) {
        out.event_time = fields.time(message, "E");
        const auto raw_order = fields.require_object(message, "o");
        if (!raw_order) {
            return;
        }
        Object order(*raw_order);
        out.symbol = fields.string(order, "s");
        out.side = fields.enumeration<Side>(order, "S");
        out.quantity = fields.decimal(order, "q");
        out.price = fields.decimal(order, "p");
        out.average_price = fields.decimal(order, "ap");
        out.status = fields.enumeration<OrderStatus>(order, "X");
        out.last_filled = fields.decimal(order, "l");
        out.filled = fields.decimal(order, "z");
        out.time = fields.time(order, "T");
    }

    void read_kline_update(Fields& fields, Object& message, KlineUpdate& out) {
        out.event_time = fields.time(message, "E");
        out.symbol = fields.string(message, "s");
        const auto raw_kline = fields.require_object(message, "k");
        if (!raw_kline) {
            return;
        }
        Object kline(*raw_kline);
        out.kline.start = fields.time(kline, "t");
        out.kline.end = fields.time(kline, "T");
        out.kline.interval = fields.enumeration<KlineInterval>(kline, "i");
        out.kline.open = fields.decimal(kline, "o");
        out.kline.close = fields.decimal(kline, "c");
        out.kline.high = fields.decimal(kline, "h");
        out.kline.low = fields.decimal(kline, "l");
        out.kline.volume = fields.decimal(kline, "v");
        out.kline.trades = fields.number<std::uint64_t>(kline, "n");
        out.kline.closed = fields.boolean(kline, "x");
    }
}
