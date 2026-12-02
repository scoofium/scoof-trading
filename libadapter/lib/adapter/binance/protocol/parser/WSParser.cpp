#include "adapter/binance/protocol/parser/WSParser.h"

#include "adapter/binance/protocol/details/Readers.h"
#include "adapter/common/protocol/details/JsonDocument.h"

namespace scoof::binance {
    namespace dom = simdjson::dom;
    using protocol::details::Fields;
    using protocol::details::Object;

    namespace {
        // A push read by `read` into a T.
        template<typename T, typename Read>
        Message read_as(Fields& fields, Object& message, Read read) {
            T out;
            read(fields, message, out);
            return out;
        }

        Message read_push(Fields& fields, Object& message, const std::string_view type) {
            if (type == "aggTrade") {
                return read_as<AggTrade>(fields, message, details::read_agg_trade);
            }
            if (type == "bookTicker") {
                return read_as<BookTicker>(fields, message, details::read_book_ticker);
            }
            if (type == "depthUpdate") {
                return read_as<DepthUpdate>(fields, message, details::read_depth_update);
            }
            if (type == "markPriceUpdate") {
                return read_as<MarkPrice>(fields, message, details::read_mark_price);
            }
            if (type == "forceOrder") {
                return read_as<ForceOrder>(fields, message, details::read_force_order);
            }
            if (type == "kline") {
                return read_as<KlineUpdate>(fields, message, details::read_kline_update);
            }
            if (type == "ORDER_TRADE_UPDATE") {
                return read_as<OrderUpdate>(fields, message, details::read_order_update);
            }
            if (type == "ACCOUNT_UPDATE") {
                return read_as<AccountUpdate>(fields, message, details::read_account_update);
            }
            if (type == "listenKeyExpired") {
                return read_as<ListenKeyExpired>(fields, message, details::read_listen_key_expired);
            }
            // The user data stream's other events are written in capitals; anything else is a
            // market stream the parser does not read.
            if (!type.empty() && type.find_first_of("abcdefghijklmnopqrstuvwxyz") == std::string_view::npos) {
                return OtherEvent{.type = std::string(type)};
            }
            fields.fail(ParseErrc::unknown_topic, "e");
            return StreamResponse{};
        }

        // {"result":null,"id":1}, or a refusal: {"error":{"code":..,"msg":..},"id":1}, or its
        // code and msg in the frame itself.
        StreamResponse read_response(Fields& fields, Object& message) {
            StreamResponse out;
            out.id = fields.optional_number<std::uint64_t>(message, "id");
            if (const auto raw_error = fields.optional_object(message, "error")) {
                Object error(*raw_error);
                out.code = fields.number<int>(error, "code");
                out.msg = fields.optional_string(error, "msg");
            } else {
                out.code = fields.optional_number<int>(message, "code");
                out.msg = fields.optional_string(message, "msg");
            }
            return out;
        }

        Message read_message(Fields& fields, Object& message) {
            if (const auto type = fields.optional_view(message, "e")) {
                return read_push(fields, message, *type);
            }
            if (message.contains("id") || message.contains("result") || message.contains("code") || message.contains("error")) {
                return read_response(fields, message);
            }
            fields.fail(ParseErrc::unknown_message, {});
            return StreamResponse{};
        }
    }

    std::expected<Message, ParseError> WSParser::parse(const std::string_view json) {
        const auto root = _buffers.document().parse(json);
        if (!root) {
            return std::unexpected(ParseError{ParseErrc::invalid_json, {}});
        }

        Object message(*root);
        Fields fields;
        Message result;
        // Unwrapped pushes, the most, first: their event type is their first field.
        if (const auto type = fields.optional_view(message, "e")) {
            result = read_push(fields, message, *type);
        } else if (const auto data = fields.optional_object(message, "data"); data && message.contains("stream")) {
            Object push(*data); // a combined stream's
            result = read_message(fields, push);
        } else {
            result = read_message(fields, message);
        }

        if (fields.failed()) {
            return std::unexpected(fields.error());
        }
        return result;
    }
}
