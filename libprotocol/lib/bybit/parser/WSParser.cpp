#include "WSParser.h"

#include "bybit/details/JsonFields.h"
#include "bybit/details/Readers.h"

namespace scoof::bybit {
    namespace dom = simdjson::dom;
    using details::Fields;
    using details::Object;

    namespace {
        // The topic's first part, which names its kind: "orderbook" of "orderbook.50.BTCUSDT".
        std::string_view kind_of(const std::string_view topic) noexcept {
            return topic.substr(0, topic.find('.'));
        }

        OpResponse read_op_response(Fields& fields, Object& message) {
            OpResponse out;
            out.success = fields.optional_bool(message, "success", true);
            out.ret_msg = fields.optional_string(message, "ret_msg");
            out.conn_id = fields.optional_string(message, "conn_id");
            out.req_id = fields.optional_string(message, "req_id");
            out.op = fields.string(message, "op");
            if (const auto element = message.find("args")) {
                const dom::array args = fields.array(*element, "args");
                if (fields.failed()) {
                    return out;
                }
                out.args.reserve(args.size());
                for (const dom::element arg: args) {
                    std::string_view text;
                    if (arg.get_string().get(text) != simdjson::SUCCESS) {
                        fields.fail(ParseErrc::invalid_field, "args");
                        break;
                    }
                    out.args.emplace_back(text);
                }
            }
            return out;
        }

        // A private push: its envelope, and each item of "data" read by `read`.
        template<typename T, typename Read>
        PrivateUpdate<T> read_private(Fields& fields, Object& message, const std::string_view topic, Read read) {
            PrivateUpdate<T> out;
            out.topic = topic;
            out.id = fields.optional_string(message, "id");
            out.creation_time = fields.time(message, "creationTime");
            const dom::array data = fields.array(message, "data");
            if (fields.failed()) {
                return out;
            }
            out.data.reserve(data.size());
            for (const dom::element element: data) {
                const dom::object raw_item = fields.object(element, "data");
                if (fields.failed()) {
                    break;
                }
                Object item(raw_item);
                read(fields, item, out.data.emplace_back());
            }
            return out;
        }

        Message read_push(Fields& fields, Object& message, const std::string_view topic) {
            const std::string_view kind = kind_of(topic);
            if (kind == "orderbook") {
                OrderBookUpdate out;
                details::read_order_book(fields, message, topic, out);
                return out;
            }
            if (kind == "publicTrade") {
                PublicTrades out;
                details::read_public_trades(fields, message, out);
                return out;
            }
            if (kind == "tickers") {
                Ticker out;
                details::read_ticker(fields, message, out);
                return out;
            }
            if (kind == "kline") {
                KlineUpdate out;
                details::read_kline(fields, message, topic, out);
                return out;
            }
            if (kind == "order") {
                return read_private<Order>(fields, message, topic, details::read_order);
            }
            if (kind == "execution") {
                return read_private<Execution>(fields, message, topic, details::read_execution);
            }
            if (kind == "position") {
                return read_private<Position>(fields, message, topic, details::read_position);
            }
            if (kind == "wallet") {
                return read_private<Wallet>(fields, message, topic, details::read_wallet);
            }
            fields.fail(ParseErrc::unknown_topic, "topic");
            return OpResponse{};
        }
    }

    struct WSParser::Impl final {
        dom::parser parser;
        std::string buffer; // the frame, followed by the padding simdjson reads past its end
    };

    WSParser::WSParser():
        _impl(std::make_unique<Impl>()) {}

    WSParser::~WSParser() = default;
    WSParser::WSParser(WSParser&&) noexcept = default;
    WSParser& WSParser::operator=(WSParser&&) noexcept = default;

    std::expected<Message, ParseError> WSParser::parse(const std::string_view json) {
        // Copied, so that simdjson may read whole blocks past the end of the frame.
        std::string& buffer = _impl->buffer;
        buffer.assign(json);
        buffer.resize(json.size() + simdjson::SIMDJSON_PADDING);

        dom::element document;
        dom::object root;
        if (_impl->parser.parse(buffer.data(), json.size(), false).get(document) != simdjson::SUCCESS
            || document.get_object().get(root) != simdjson::SUCCESS) {
            return std::unexpected(ParseError{ParseErrc::invalid_json, {}});
        }

        Object message(root);
        Fields fields;
        Message result;
        if (const auto topic = fields.optional_view(message, "topic")) {
            result = read_push(fields, message, *topic);
        } else if (message.contains("op")) {
            result = read_op_response(fields, message);
        } else {
            fields.fail(ParseErrc::unknown_message, {});
        }

        if (fields.failed()) {
            return std::unexpected(fields.error());
        }
        return result;
    }
}
