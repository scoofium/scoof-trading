#include "WSParser.h"

#include <limits>
#include <string_view>
#include <utility>
#include <vector>

#include "common/json/JsonDocument.h"
#include "okx/details/Readers.h"

namespace scoof::okx {
    namespace dom = simdjson::dom;
    using protocol::json::Fields;
    using protocol::json::Object;

    namespace {
        // Book channels, whose pushes are BookUpdates.
        bool is_book(const std::string_view channel) noexcept {
            return channel == "books" || channel == "books5" || channel == "bbo-tbt" || channel == "books-l2-tbt" || channel == "books50-l2-tbt";
        }

        // The arg of a push or an event, which must be an object.
        ChannelArg read_arg(Fields& fields, const dom::element element) {
            const dom::object raw_arg = fields.object(element, "arg");
            if (fields.failed()) {
                return {};
            }
            Object arg(raw_arg);
            return details::read_arg(fields, arg);
        }

        Event read_event(Fields& fields, Object& message) {
            Event out;
            out.id = fields.optional_string(message, "id");
            out.event = fields.enumeration<EventType>(message, "event");
            if (const auto arg = message.find("arg")) {
                out.arg = read_arg(fields, *arg);
            }
            // A string of digits, as "60012", or absent on success.
            const auto code = fields.optional_integer(message, "code").value_or(0);
            if (code < 0 || code > std::numeric_limits<int>::max()) {
                fields.fail(ParseErrc::invalid_field, "code");
            }
            out.code = static_cast<int>(code);
            out.msg = fields.optional_string(message, "msg");
            out.channel = fields.optional_string(message, "channel");
            out.conn_count = fields.optional_count(message, "connCount");
            out.conn_id = fields.optional_string(message, "connId");
            return out;
        }

        // Each object of "data", read by `read`.
        template<typename T, typename Read>
        void read_items(Fields& fields, Object& message, std::vector<T>& out, Read read) {
            const dom::array data = fields.array(message, "data");
            if (fields.failed()) {
                return;
            }
            out.reserve(data.size());
            for (const dom::element element: data) {
                const dom::object raw_item = fields.object(element, "data");
                if (fields.failed()) {
                    return;
                }
                Object item(raw_item);
                read(fields, item, out.emplace_back());
            }
        }

        template<typename T, typename Read>
        Push<T> read_push(Fields& fields, Object& message, ChannelArg arg, Read read) {
            Push<T> out{.arg = std::move(arg)};
            read_items(fields, message, out.data, read);
            return out;
        }

        BookUpdate read_book_update(Fields& fields, Object& message, ChannelArg arg) {
            BookUpdate out{.arg = std::move(arg)};
            // "books5" and "bbo-tbt" send no action: each of their pushes is a snapshot.
            out.action = fields.optional_enum<BookAction>(message, "action").value_or(BookAction::Snapshot);
            read_items(fields, message, out.data, details::read_book);
            return out;
        }

        CandleUpdate read_candle_update(Fields& fields, Object& message, ChannelArg arg) {
            CandleUpdate out{.arg = std::move(arg)};
            out.bar = out.arg.channel.substr(std::string_view("candle").size());
            if (out.bar.empty()) {
                fields.fail(ParseErrc::invalid_field, "channel");
                return out;
            }
            const dom::array data = fields.array(message, "data");
            if (fields.failed()) {
                return out;
            }
            out.data.reserve(data.size());
            for (const dom::element element: data) {
                details::read_candle(fields, element, out.data.emplace_back());
                if (fields.failed()) {
                    break;
                }
            }
            return out;
        }

        Message read_push_of(Fields& fields, Object& message, ChannelArg arg) {
            const std::string_view channel = arg.channel;
            if (channel == "tickers") {
                return read_push<Ticker>(fields, message, std::move(arg), details::read_ticker);
            }
            if (channel == "trades" || channel == "trades-all") {
                return read_push<Trade>(fields, message, std::move(arg), details::read_trade);
            }
            if (is_book(channel)) {
                return read_book_update(fields, message, std::move(arg));
            }
            if (channel.starts_with("candle")) {
                return read_candle_update(fields, message, std::move(arg));
            }
            if (channel == "orders") {
                return read_push<Order>(fields, message, std::move(arg), details::read_order);
            }
            if (channel == "account") {
                return read_push<Account>(fields, message, std::move(arg), details::read_account);
            }
            if (channel == "positions") {
                return read_push<Position>(fields, message, std::move(arg), details::read_position);
            }
            fields.fail(ParseErrc::unknown_topic, "channel");
            return Event{};
        }
    }

    struct WSParser::Impl final {
        protocol::json::JsonDocument document;
    };

    WSParser::WSParser():
        _impl(std::make_unique<Impl>()) {}

    WSParser::~WSParser() = default;
    WSParser::WSParser(WSParser&&) noexcept = default;
    WSParser& WSParser::operator=(WSParser&&) noexcept = default;

    std::expected<Message, ParseError> WSParser::parse(const std::string_view text) {
        if (text == "pong") {
            return Pong{};
        }

        const auto root = _impl->document.parse(text);
        if (!root) {
            return std::unexpected(ParseError{ParseErrc::invalid_json, {}});
        }

        Object message(*root);
        Fields fields;
        Message result;
        // An event may have an "arg" too: the channel it answers for.
        if (message.contains("event")) {
            result = read_event(fields, message);
        } else if (const auto arg = message.find("arg")) {
            ChannelArg channel = read_arg(fields, *arg);
            if (!fields.failed()) {
                result = read_push_of(fields, message, std::move(channel));
            }
        } else {
            fields.fail(ParseErrc::unknown_message, {});
        }

        if (fields.failed()) {
            return std::unexpected(fields.error());
        }
        return result;
    }
}
