#include "adapter/okx/protocol/parser/RestParser.h"

#include <utility>

#include "adapter/common/protocol/details/JsonDocument.h"
#include "adapter/common/protocol/details/JsonFields.h"
#include "adapter/okx/protocol/details/Readers.h"

namespace scoof::okx {
    namespace dom = simdjson::dom;
    using protocol::details::Fields;
    using protocol::details::Object;

    namespace {
        // Whether a response's "data" is read when its code is not zero: not unless the endpoint
        // says per item why it failed, as the trading endpoints do.
        enum class OnFailure: bool {
            no_data,
            data_if_present,
        };

        // The envelope of a response, and its "data" read by `read` unless OKX rejected the
        // request, in which case the data is empty, or what there is of it for `on_failure`.
        template<typename T, typename Read>
        [[nodiscard]]
        std::expected<RestResponse<T>, ParseError> read_response(protocol::details::JsonDocument& document, const std::string_view json, Read read,
                                                                 const OnFailure on_failure = OnFailure::no_data) {
            const auto root = document.parse(json);
            if (!root) {
                return std::unexpected(ParseError{ParseErrc::invalid_json, {}});
            }

            Object message(*root);
            Fields fields;
            RestResponse<T> out;
            out.code = fields.number<int>(message, "code"); // a string of digits, as "51000"
            out.msg = fields.optional_string(message, "msg");
            const bool read_data = out.ok() || (on_failure == OnFailure::data_if_present && message.contains("data"));
            if (read_data && !fields.failed()) {
                read(fields, message, out.data);
            }

            if (fields.failed()) {
                return std::unexpected(fields.error());
            }
            return out;
        }

        // The fields are read in OKX's order, which is alphabetical.
        void read_instrument(Fields& fields, Object& item, InstrumentInfo& out) {
            out.base_ccy = fields.optional_string(item, "baseCcy");
            out.contract_multiplier = fields.optional_decimal(item, "ctMult");
            out.contract_type = fields.optional_enum<ContractType>(item, "ctType");
            out.contract_value = fields.optional_decimal(item, "ctVal");
            out.contract_value_ccy = fields.optional_string(item, "ctValCcy");
            if (const auto expiry = fields.optional_time(item, "expTime"); expiry && expiry->count() != 0) {
                out.expiry_time = expiry;
            }
            out.inst_family = fields.optional_string(item, "instFamily");
            out.inst_id = fields.string(item, "instId");
            out.inst_type = fields.enumeration<InstType>(item, "instType");
            out.max_leverage = fields.optional_decimal(item, "lever");
            out.list_time = fields.optional_time(item, "listTime");
            out.lot_size = fields.optional_decimal(item, "lotSz").value_or(protocol::Decimal(0, 0));
            out.max_limit_amount = fields.optional_decimal(item, "maxLmtAmt");
            out.max_limit_size = fields.optional_decimal(item, "maxLmtSz");
            out.max_market_amount = fields.optional_decimal(item, "maxMktAmt");
            out.max_market_size = fields.optional_decimal(item, "maxMktSz");
            out.min_size = fields.optional_decimal(item, "minSz").value_or(protocol::Decimal(0, 0));
            out.option_type = fields.optional_enum<OptionType>(item, "optType");
            out.quote_ccy = fields.optional_string(item, "quoteCcy");
            out.settle_ccy = fields.optional_string(item, "settleCcy");
            out.state = fields.enumeration<InstrumentState>(item, "state");
            out.strike = fields.optional_decimal(item, "stk");
            out.tick_size = fields.optional_decimal(item, "tickSz").value_or(protocol::Decimal(0, 0));
            out.underlying = fields.optional_string(item, "uly");
        }

        void read_instruments(Fields& fields, Object& message, std::vector<InstrumentInfo>& out) {
            fields.objects(message, "data", out, read_instrument);
        }

        // Arrays, as on the candle channels.
        void read_candles(Fields& fields, Object& message, std::vector<Candle>& out) {
            const dom::array data = fields.array(message, "data");
            if (fields.failed()) {
                return;
            }
            out.reserve(data.size());
            for (const dom::element element: data) {
                details::read_candle(fields, element, out.emplace_back());
                if (fields.failed()) {
                    return;
                }
            }
        }

        // Objects, as on the trade channels, with their fields in another order.
        void read_trades(Fields& fields, Object& message, std::vector<Trade>& out) {
            fields.objects(message, "data", out, details::read_trade);
        }

        // Alphabetical, as OKX writes them.
        void read_bill(Fields& fields, Object& item, Bill& out) {
            out.bal_chg = fields.decimal(item, "balChg");
            out.bill_id = fields.string(item, "billId");
            out.ccy = fields.string(item, "ccy");
            out.inst_id = fields.optional_string(item, "instId");
            out.inst_type = fields.optional_string(item, "instType");
            out.px = fields.optional_decimal(item, "px");
            out.sub_type = fields.string(item, "subType");
            out.sz = fields.optional_decimal(item, "sz");
            out.ts = fields.time(item, "ts");
            out.type = fields.string(item, "type");
        }

        void read_bills(Fields& fields, Object& message, std::vector<Bill>& out) {
            fields.objects(message, "data", out, read_bill);
        }

        // Alphabetical, as OKX writes them; the place, amend and cancel answers each have some.
        void read_order_ack(Fields& fields, Object& item, OrderAck& out) {
            out.cl_ord_id = fields.optional_string(item, "clOrdId");
            out.ord_id = fields.optional_string(item, "ordId");
            out.req_id = fields.optional_string(item, "reqId");
            out.s_code = fields.number<int>(item, "sCode");
            out.s_msg = fields.optional_string(item, "sMsg");
            out.tag = fields.optional_string(item, "tag");
            out.ts = fields.optional_time(item, "ts");
        }

        void read_order_acks(Fields& fields, Object& message, std::vector<OrderAck>& out) {
            fields.objects(message, "data", out, read_order_ack);
        }
    }

    std::expected<RestResponse<std::vector<InstrumentInfo>>, ParseError> RestParser::instruments(const std::string_view json) {
        return read_response<std::vector<InstrumentInfo>>(_buffers.document(), json, read_instruments);
    }

    std::expected<RestResponse<std::vector<Candle>>, ParseError> RestParser::candles(const std::string_view json) {
        return read_response<std::vector<Candle>>(_buffers.document(), json, read_candles);
    }

    std::expected<RestResponse<std::vector<Trade>>, ParseError> RestParser::trades(const std::string_view json) {
        return read_response<std::vector<Trade>>(_buffers.document(), json, read_trades);
    }

    std::expected<RestResponse<std::vector<Bill>>, ParseError> RestParser::bills(const std::string_view json) {
        return read_response<std::vector<Bill>>(_buffers.document(), json, read_bills);
    }

    std::expected<RestResponse<std::vector<OrderAck>>, ParseError> RestParser::order_acks(const std::string_view json) {
        return read_response<std::vector<OrderAck>>(_buffers.document(), json, read_order_acks, OnFailure::data_if_present);
    }
}
