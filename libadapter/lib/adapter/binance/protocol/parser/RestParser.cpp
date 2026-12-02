#include "adapter/binance/protocol/parser/RestParser.h"

#include "adapter/binance/protocol/details/Readers.h"
#include "adapter/common/protocol/details/JsonDocument.h"

namespace scoof::binance {
    namespace dom = simdjson::dom;
    using protocol::details::Fields;
    using protocol::details::Object;

    namespace {
        // The body `json`: Binance's refusal, an object with a code below zero, or else what
        // `read` reads from its root. An object with a code of zero or more is an answer of
        // success that says only that, as some are.
        template<typename T, typename Read>
        [[nodiscard]]
        std::expected<RestResponse<T>, ParseError> read_response(protocol::details::JsonDocument& document, const std::string_view json, Read read) {
            const auto root = document.parse_any(json);
            if (!root) {
                return std::unexpected(ParseError{ParseErrc::invalid_json, {}});
            }

            Fields fields;
            RestResponse<T> out;
            dom::object raw;
            if (root->get_object().get(raw) == simdjson::SUCCESS) {
                Object object(raw);
                if (const auto code = fields.optional_number<int>(object, "code")) {
                    out.code = *code;
                    out.msg = fields.optional_string(object, "msg");
                }
            }
            if (out.ok() && !fields.failed()) {
                read(fields, *root, out.result);
            }

            if (fields.failed()) {
                return std::unexpected(fields.error());
            }
            return out;
        }
    }

    std::expected<RestResponse<ExchangeInfo>, ParseError> RestParser::exchange_info(const std::string_view json) {
        return read_response<ExchangeInfo>(_buffers.document(), json, details::read_exchange_info);
    }

    std::expected<RestResponse<BookSnapshot>, ParseError> RestParser::depth(const std::string_view json) {
        return read_response<BookSnapshot>(_buffers.document(), json, details::read_book_snapshot);
    }

    std::expected<RestResponse<KlineHistory>, ParseError> RestParser::klines(const std::string_view json) {
        return read_response<KlineHistory>(_buffers.document(), json, details::read_klines);
    }

    std::expected<RestResponse<AggTrades>, ParseError> RestParser::agg_trades(const std::string_view json) {
        return read_response<AggTrades>(_buffers.document(), json, details::read_agg_trades);
    }

    std::expected<RestResponse<ServerTime>, ParseError> RestParser::server_time(const std::string_view json) {
        return read_response<ServerTime>(_buffers.document(), json, details::read_server_time);
    }

    std::expected<RestResponse<ListenKey>, ParseError> RestParser::listen_key(const std::string_view json) {
        return read_response<ListenKey>(_buffers.document(), json, details::read_listen_key);
    }

    std::expected<RestResponse<Order>, ParseError> RestParser::order(const std::string_view json) {
        return read_response<Order>(_buffers.document(), json, details::read_order);
    }

    std::expected<RestResponse<Orders>, ParseError> RestParser::orders(const std::string_view json) {
        return read_response<Orders>(_buffers.document(), json, details::read_orders);
    }

    std::expected<RestResponse<PositionRisks>, ParseError> RestParser::positions(const std::string_view json) {
        return read_response<PositionRisks>(_buffers.document(), json, details::read_position_risks);
    }

    std::expected<RestResponse<AssetBalances>, ParseError> RestParser::balances(const std::string_view json) {
        return read_response<AssetBalances>(_buffers.document(), json, details::read_balances);
    }

    std::expected<RestResponse<Incomes>, ParseError> RestParser::incomes(const std::string_view json) {
        return read_response<Incomes>(_buffers.document(), json, details::read_incomes);
    }

    std::expected<RestResponse<AccountTrades>, ParseError> RestParser::account_trades(const std::string_view json) {
        return read_response<AccountTrades>(_buffers.document(), json, details::read_account_trades);
    }

    std::expected<RestResponse<PositionMode>, ParseError> RestParser::position_mode(const std::string_view json) {
        return read_response<PositionMode>(_buffers.document(), json, details::read_position_mode);
    }
}
