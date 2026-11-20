#include <charconv>
#include <chrono>
#include <cstdint>
#include <limits>
#include <string_view>

#include "adapter/okx/protocol/details/Readers.h"
#include "tools/Config.h"

namespace scoof::okx::details {
    namespace {
        // A level, [price, size, "0", orders]: the third is deprecated, the fourth is absent
        // from some channels.
        SCOOF_FLATTEN
        void read_levels(Fields& fields, const dom::array levels, const std::string_view key, std::vector<BookLevel>& out) {
            out.reserve(levels.size());
            for (const dom::element level: levels) {
                dom::array entries;
                std::string_view price;
                std::string_view size;
                if (level.get_array().get(entries) != simdjson::SUCCESS || entries.size() < 2
                    || entries.at(0).get_string().get(price) != simdjson::SUCCESS
                    || entries.at(1).get_string().get(size) != simdjson::SUCCESS) {
                    return fields.fail(ParseErrc::invalid_field, key);
                }
                const auto parsed_price = protocol::parse_decimal(price);
                const auto parsed_size = protocol::parse_decimal(size);
                if (!parsed_price || !parsed_size) {
                    return fields.fail(ParseErrc::invalid_field, key);
                }
                std::uint64_t orders = 0;
                std::string_view orders_text;
                if (entries.size() >= 4) {
                    if (entries.at(3).get_string().get(orders_text) != simdjson::SUCCESS
                        || std::from_chars(orders_text.data(), orders_text.data() + orders_text.size(), orders).ptr != orders_text.data() + orders_text.size()) {
                        return fields.fail(ParseErrc::invalid_field, key);
                    }
                }
                out.push_back({*parsed_price, *parsed_size, orders});
            }
        }

        // The decimal at `index` of a candle; rounded to fit for the volumes, exact for prices.
        protocol::Decimal candle_decimal(Fields& fields, const dom::array candle, const std::size_t index, const bool rounded = false) {
            std::string_view text;
            if (candle.at(index).get_string().get(text) != simdjson::SUCCESS) {
                fields.fail(ParseErrc::invalid_field, "data");
                return protocol::Decimal(0, 0);
            }
            return rounded ? fields.rounded_decimal_of(text, "data") : fields.decimal_of(text, "data");
        }
    }

    ChannelArg read_arg(Fields& fields, Object& arg) {
        ChannelArg out;
        out.channel = fields.string(arg, "channel");
        out.inst_type = fields.optional_string(arg, "instType");
        out.inst_family = fields.optional_string(arg, "instFamily");
        out.inst_id = fields.optional_string(arg, "instId");
        out.uid = fields.optional_string(arg, "uid");
        return out;
    }

    void read_ticker(Fields& fields, Object& item, Ticker& out) {
        out.inst_type = fields.enumeration<InstType>(item, "instType");
        out.inst_id = fields.string(item, "instId");
        out.last_price = fields.optional_decimal(item, "last");
        out.last_size = fields.optional_decimal(item, "lastSz");
        out.ask_price = fields.optional_decimal(item, "askPx");
        out.ask_size = fields.optional_decimal(item, "askSz");
        out.bid_price = fields.optional_decimal(item, "bidPx");
        out.bid_size = fields.optional_decimal(item, "bidSz");
        out.open_24h = fields.optional_decimal(item, "open24h");
        out.high_24h = fields.optional_decimal(item, "high24h");
        out.low_24h = fields.optional_decimal(item, "low24h");
        out.volume_ccy_24h = fields.optional_rounded_decimal(item, "volCcy24h");
        out.volume_24h = fields.optional_rounded_decimal(item, "vol24h");
        out.ts = fields.time(item, "ts");
    }

    void read_funding_rate(Fields& fields, Object& item, FundingRate& out) {
        out.funding_rate = fields.optional_rounded_decimal(item, "fundingRate");
        out.funding_time = fields.time(item, "fundingTime");
        out.inst_id = fields.string(item, "instId");
        out.inst_type = fields.enumeration<InstType>(item, "instType");
        out.max_funding_rate = fields.optional_rounded_decimal(item, "maxFundingRate");
        out.min_funding_rate = fields.optional_rounded_decimal(item, "minFundingRate");
        out.next_funding_rate = fields.optional_rounded_decimal(item, "nextFundingRate");
        out.next_funding_time = fields.optional_time(item, "nextFundingTime");
        out.ts = fields.time(item, "ts");
    }

    void read_liquidation_order(Fields& fields, Object& item, LiquidationOrder& out) {
        fields.objects(item, "details", out.details, [](Fields& in, Object& detail, LiquidationDetail& liquidation) {
            liquidation.bk_loss = in.optional_rounded_decimal(detail, "bkLoss");
            liquidation.bk_px = in.optional_decimal(detail, "bkPx");
            liquidation.ccy = in.optional_string(detail, "ccy");
            liquidation.pos_side = in.optional_enum<PositionSide>(detail, "posSide");
            liquidation.side = in.optional_enum<Side>(detail, "side");
            liquidation.sz = in.decimal(detail, "sz");
            liquidation.ts = in.time(detail, "ts");
        });
        out.inst_family = fields.optional_string(item, "instFamily");
        out.inst_id = fields.string(item, "instId");
        out.inst_type = fields.enumeration<InstType>(item, "instType");
        out.uly = fields.optional_string(item, "uly");
    }

    void read_trade(Fields& fields, Object& item, Trade& out) {
        out.inst_id = fields.string(item, "instId");
        out.trade_id = fields.string(item, "tradeId");
        out.price = fields.decimal(item, "px");
        out.size = fields.decimal(item, "sz");
        out.side = fields.enumeration<Side>(item, "side");
        out.ts = fields.time(item, "ts");
        if (const auto count = fields.optional_count(item, "count"); count != 0) {
            out.count = count;
        }
    }

    void read_book(Fields& fields, Object& item, Book& out) {
        const dom::array asks = fields.array(item, "asks");
        const dom::array bids = fields.array(item, "bids");
        if (fields.failed()) {
            return;
        }
        read_levels(fields, asks, "asks", out.asks);
        read_levels(fields, bids, "bids", out.bids);
        out.ts = fields.time(item, "ts");
        if (const auto checksum = fields.optional_integer(item, "checksum")) {
            if (*checksum < std::numeric_limits<std::int32_t>::min() || *checksum > std::numeric_limits<std::int32_t>::max()) {
                fields.fail(ParseErrc::invalid_field, "checksum");
            } else {
                out.checksum = static_cast<std::int32_t>(*checksum);
            }
        }
        out.prev_seq_id = fields.optional_integer(item, "prevSeqId");
        out.seq_id = fields.optional_integer(item, "seqId");
    }

    void read_candle(Fields& fields, const dom::element item, Candle& out) {
        // [ts, open, high, low, close, vol, volCcy, volCcyQuote, confirm], all strings.
        dom::array candle;
        if (item.get_array().get(candle) != simdjson::SUCCESS || candle.size() < 9) {
            return fields.fail(ParseErrc::invalid_field, "data");
        }
        std::string_view ts;
        std::string_view confirm;
        std::int64_t start = 0;
        if (candle.at(0).get_string().get(ts) != simdjson::SUCCESS
            || std::from_chars(ts.data(), ts.data() + ts.size(), start).ptr != ts.data() + ts.size()
            || candle.at(8).get_string().get(confirm) != simdjson::SUCCESS || (confirm != "0" && confirm != "1")) {
            return fields.fail(ParseErrc::invalid_field, "data");
        }
        out.start = std::chrono::milliseconds(start);
        out.open = candle_decimal(fields, candle, 1);
        out.high = candle_decimal(fields, candle, 2);
        out.low = candle_decimal(fields, candle, 3);
        out.close = candle_decimal(fields, candle, 4);
        out.volume = candle_decimal(fields, candle, 5, true);
        out.volume_ccy = candle_decimal(fields, candle, 6, true);
        out.volume_ccy_quote = candle_decimal(fields, candle, 7, true);
        out.confirm = confirm == "1";
    }
}
