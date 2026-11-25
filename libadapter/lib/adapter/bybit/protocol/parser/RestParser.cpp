#include "adapter/bybit/protocol/parser/RestParser.h"

#include <chrono>
#include <utility>

#include "adapter/bybit/protocol/details/RestReaders.h"
#include "adapter/common/protocol/details/JsonDocument.h"
#include "adapter/common/protocol/details/JsonFields.h"

namespace scoof::bybit {
    using protocol::details::Fields;
    using protocol::details::Object;

    namespace {
        // The envelope of a response, and its "result" read by `read` unless Bybit rejected the
        // request, in which case the result is empty.
        template<typename T, typename Read>
        [[nodiscard]]
        std::expected<RestResponse<T>, ParseError> read_response(protocol::details::JsonDocument& document, const std::string_view json, Read read) {
            const auto root = document.parse(json);
            if (!root) {
                return std::unexpected(ParseError{ParseErrc::invalid_json, {}});
            }

            Object message(*root);
            Fields fields;
            RestResponse<T> out;
            out.ret_code = fields.number<int>(message, "retCode");
            out.ret_msg = fields.optional_string(message, "retMsg");
            if (out.ok() && !fields.failed()) {
                if (const auto raw_result = fields.require_object(message, "result")) {
                    Object result(*raw_result);
                    read(fields, result, out.result);
                }
            }
            out.time = fields.optional_time(message, "time").value_or(std::chrono::milliseconds{});

            if (fields.failed()) {
                return std::unexpected(fields.error());
            }
            return out;
        }
    }

    std::expected<RestResponse<InstrumentsPage>, ParseError> RestParser::instruments(const std::string_view json) {
        return read_response<InstrumentsPage>(_buffers.document(), json, details::read_instruments);
    }

    std::expected<RestResponse<KlineHistory>, ParseError> RestParser::kline_history(const std::string_view json) {
        return read_response<KlineHistory>(_buffers.document(), json, details::read_kline_history);
    }

    std::expected<RestResponse<RecentTrades>, ParseError> RestParser::recent_trades(const std::string_view json) {
        return read_response<RecentTrades>(_buffers.document(), json, details::read_recent_trades);
    }

    std::expected<RestResponse<ServerTime>, ParseError> RestParser::server_time(const std::string_view json) {
        return read_response<ServerTime>(_buffers.document(), json, details::read_server_time);
    }

    std::expected<RestResponse<OrderAck>, ParseError> RestParser::order_ack(const std::string_view json) {
        return read_response<OrderAck>(_buffers.document(), json, details::read_order_ack);
    }

    std::expected<RestResponse<OrdersPage>, ParseError> RestParser::orders(const std::string_view json) {
        return read_response<OrdersPage>(_buffers.document(), json, details::read_orders_page);
    }

    std::expected<RestResponse<PositionsPage>, ParseError> RestParser::positions(const std::string_view json) {
        return read_response<PositionsPage>(_buffers.document(), json, details::read_positions_page);
    }

    std::expected<RestResponse<WalletBalance>, ParseError> RestParser::wallet_balance(const std::string_view json) {
        return read_response<WalletBalance>(_buffers.document(), json, details::read_wallet_balance);
    }

    std::expected<RestResponse<ExecutionsPage>, ParseError> RestParser::executions(const std::string_view json) {
        return read_response<ExecutionsPage>(_buffers.document(), json, details::read_executions_page);
    }
}
