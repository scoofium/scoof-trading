#include "RestParser.h"

#include <cstdint>
#include <limits>
#include <utility>

#include "common/json/JsonDocument.h"
#include "common/json/JsonFields.h"

namespace scoof::okx {
    namespace dom = simdjson::dom;
    using protocol::json::Fields;
    using protocol::json::Object;

    namespace {
        // The envelope of a response, and its "data" read by `read` unless OKX rejected the
        // request, in which case the data is empty.
        template<typename T, typename Read>
        std::expected<RestResponse<T>, ParseError> read_response(protocol::json::JsonDocument& document, const std::string_view json, Read read) {
            const auto root = document.parse(json);
            if (!root) {
                return std::unexpected(ParseError{ParseErrc::invalid_json, {}});
            }

            Object message(*root);
            Fields fields;
            RestResponse<T> out;
            // A string of digits, as "51000".
            const std::int64_t code = fields.integer(message, "code");
            if (code < 0 || code > std::numeric_limits<int>::max()) {
                fields.fail(ParseErrc::invalid_field, "code");
            }
            out.code = static_cast<int>(code);
            out.msg = fields.optional_string(message, "msg");
            if (out.ok() && !fields.failed()) {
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
            out.lot_size = fields.decimal(item, "lotSz");
            out.max_limit_amount = fields.optional_decimal(item, "maxLmtAmt");
            out.max_limit_size = fields.optional_decimal(item, "maxLmtSz");
            out.max_market_amount = fields.optional_decimal(item, "maxMktAmt");
            out.max_market_size = fields.optional_decimal(item, "maxMktSz");
            out.min_size = fields.decimal(item, "minSz");
            out.option_type = fields.optional_enum<OptionType>(item, "optType");
            out.quote_ccy = fields.optional_string(item, "quoteCcy");
            out.settle_ccy = fields.optional_string(item, "settleCcy");
            out.state = fields.enumeration<InstrumentState>(item, "state");
            out.strike = fields.optional_decimal(item, "stk");
            out.tick_size = fields.decimal(item, "tickSz");
            out.underlying = fields.optional_string(item, "uly");
        }

        void read_instruments(Fields& fields, Object& message, std::vector<InstrumentInfo>& out) {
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
                read_instrument(fields, item, out.emplace_back());
            }
        }
    }

    struct RestParser::Impl final {
        protocol::json::JsonDocument document;
    };

    RestParser::RestParser():
        _impl(std::make_unique<Impl>()) {}

    RestParser::~RestParser() = default;
    RestParser::RestParser(RestParser&&) noexcept = default;
    RestParser& RestParser::operator=(RestParser&&) noexcept = default;

    std::expected<RestResponse<std::vector<InstrumentInfo>>, ParseError> RestParser::instruments(const std::string_view json) {
        return read_response<std::vector<InstrumentInfo>>(_impl->document, json, read_instruments);
    }
}
