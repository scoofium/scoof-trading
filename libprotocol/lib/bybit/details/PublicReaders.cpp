#include <charconv>
#include <system_error>

#include "bybit/details/Readers.h"

namespace scoof::bybit::details {
    namespace {
        // The levels of an array of [price, size] pairs.
        void read_levels(Fields& fields, const dom::array levels, const std::string_view key, std::vector<OrderBookLevel>& out) {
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
                out.push_back({fields.decimal_of(price, key), fields.decimal_of(size, key)});
            }
        }

        // The part of `topic` after its first two dots: the symbol of "kline.5.BTCUSDT", and
        // the part between them in `middle`. Nothing if the topic has fewer parts.
        bool split_topic(const std::string_view topic, std::string_view& middle, std::string_view& symbol) noexcept {
            const auto first = topic.find('.');
            const auto second = first == std::string_view::npos ? first : topic.find('.', first + 1);
            if (second == std::string_view::npos) {
                return false;
            }
            middle = topic.substr(first + 1, second - first - 1);
            symbol = topic.substr(second + 1);
            return true;
        }
    }

    void read_order_book(Fields& fields, const dom::object message, const std::string_view topic, OrderBookUpdate& out) {
        std::string_view depth;
        std::string_view symbol;
        if (!split_topic(topic, depth, symbol)
            || std::from_chars(depth.data(), depth.data() + depth.size(), out.depth).ec != std::errc{}) {
            return fields.fail(ParseErrc::invalid_field, "topic");
        }

        out.type = fields.enumeration<UpdateType>(message, "type");
        out.ts = fields.time(message, "ts");
        out.cts = fields.optional_time(message, "cts").value_or(std::chrono::milliseconds{});
        const auto data = fields.require(message, "data");
        if (!data) {
            return;
        }
        const dom::object book = fields.object(*data, "data");
        if (fields.failed()) {
            return;
        }
        out.symbol = fields.string(book, "s");
        const dom::array bids = fields.array(book, "b");
        const dom::array asks = fields.array(book, "a");
        if (fields.failed()) {
            return;
        }
        read_levels(fields, bids, "b", out.bids);
        read_levels(fields, asks, "a", out.asks);
        out.update_id = fields.optional_count(book, "u");
        out.seq = fields.optional_count(book, "seq");
    }

    void read_public_trades(Fields& fields, const dom::object message, PublicTrades& out) {
        out.ts = fields.time(message, "ts");
        const dom::array data = fields.array(message, "data");
        if (fields.failed()) {
            return;
        }
        out.trades.reserve(data.size());
        for (const dom::element element: data) {
            const dom::object item = fields.object(element, "data");
            if (fields.failed()) {
                return;
            }
            PublicTrade& trade = out.trades.emplace_back();
            trade.time = fields.time(item, "T");
            trade.symbol = fields.string(item, "s");
            trade.side = fields.enumeration<Side>(item, "S");
            trade.size = fields.decimal(item, "v");
            trade.price = fields.decimal(item, "p");
            trade.tick_direction = fields.optional_enum<TickDirection>(item, "L");
            trade.trade_id = fields.string(item, "i");
            trade.block_trade = fields.optional_bool(item, "BT", false);
            trade.seq = fields.optional_count(item, "seq");
        }
    }

    void read_ticker(Fields& fields, const dom::object message, Ticker& out) {
        out.type = fields.enumeration<UpdateType>(message, "type");
        out.ts = fields.time(message, "ts");
        out.cross_seq = fields.optional_count(message, "cs");
        const auto data = fields.require(message, "data");
        if (!data) {
            return;
        }
        const dom::object ticker = fields.object(*data, "data");
        if (fields.failed()) {
            return;
        }

        // Options name the best bid and ask differently.
        const auto either = [&](const std::string_view key, const std::string_view option_key) {
            auto value = fields.optional_decimal(ticker, key);
            return value ? value : fields.optional_decimal(ticker, option_key);
        };

        out.symbol = fields.string(ticker, "symbol");
        out.tick_direction = fields.optional_enum<TickDirection>(ticker, "tickDirection");
        out.last_price = fields.optional_decimal(ticker, "lastPrice");
        out.bid1_price = either("bid1Price", "bidPrice");
        out.bid1_size = either("bid1Size", "bidSize");
        out.ask1_price = either("ask1Price", "askPrice");
        out.ask1_size = either("ask1Size", "askSize");
        out.prev_price_24h = fields.optional_decimal(ticker, "prevPrice24h");
        out.price_24h_pcnt = fields.optional_decimal(ticker, "price24hPcnt");
        out.high_price_24h = fields.optional_decimal(ticker, "highPrice24h");
        out.low_price_24h = fields.optional_decimal(ticker, "lowPrice24h");
        out.turnover_24h = fields.optional_decimal(ticker, "turnover24h");
        out.volume_24h = fields.optional_decimal(ticker, "volume24h");
        out.mark_price = fields.optional_decimal(ticker, "markPrice");
        out.index_price = fields.optional_decimal(ticker, "indexPrice");
        out.usd_index_price = fields.optional_decimal(ticker, "usdIndexPrice");
        out.open_interest = fields.optional_decimal(ticker, "openInterest");
        out.open_interest_value = fields.optional_decimal(ticker, "openInterestValue");
        out.funding_rate = fields.optional_decimal(ticker, "fundingRate");
        out.next_funding_time = fields.optional_time(ticker, "nextFundingTime");
    }

    void read_kline(Fields& fields, const dom::object message, const std::string_view topic, KlineUpdate& out) {
        std::string_view interval;
        std::string_view symbol;
        if (!split_topic(topic, interval, symbol) || !parse<KlineInterval>(interval)) {
            return fields.fail(ParseErrc::invalid_field, "topic");
        }
        out.symbol = symbol;
        out.interval = *parse<KlineInterval>(interval);

        out.ts = fields.time(message, "ts");
        const dom::array data = fields.array(message, "data");
        if (fields.failed()) {
            return;
        }
        out.klines.reserve(data.size());
        for (const dom::element element: data) {
            const dom::object item = fields.object(element, "data");
            if (fields.failed()) {
                return;
            }
            Kline& kline = out.klines.emplace_back();
            kline.start = fields.time(item, "start");
            kline.end = fields.time(item, "end");
            kline.interval = fields.enumeration<KlineInterval>(item, "interval");
            kline.open = fields.decimal(item, "open");
            kline.close = fields.decimal(item, "close");
            kline.high = fields.decimal(item, "high");
            kline.low = fields.decimal(item, "low");
            kline.volume = fields.decimal(item, "volume");
            kline.turnover = fields.decimal(item, "turnover");
            kline.confirm = fields.boolean(item, "confirm");
            kline.timestamp = fields.time(item, "timestamp");
        }
    }
}
