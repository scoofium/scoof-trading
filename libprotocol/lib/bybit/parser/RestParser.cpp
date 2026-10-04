#include "RestParser.h"

#include <chrono>
#include <cstdint>
#include <utility>

#include "common/json/JsonDocument.h"
#include "common/json/JsonFields.h"

namespace scoof::bybit {
    namespace dom = simdjson::dom;
    using protocol::json::Fields;
    using protocol::json::Object;

    namespace {
        // The envelope of a response, and its "result" read by `read` unless Bybit rejected the
        // request, in which case the result is empty.
        template<typename T, typename Read>
        std::expected<RestResponse<T>, ParseError> read_response(protocol::json::JsonDocument& document, const std::string_view json, Read read) {
            const auto root = document.parse(json);
            if (!root) {
                return std::unexpected(ParseError{ParseErrc::invalid_json, {}});
            }

            Object message(*root);
            Fields fields;
            RestResponse<T> out;
            const std::int64_t ret_code = fields.integer(message, "retCode");
            if (!std::in_range<int>(ret_code)) {
                fields.fail(ParseErrc::invalid_field, "retCode");
            }
            out.ret_code = static_cast<int>(ret_code);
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

        // The fields are read in the order Bybit writes them for linear contracts, the longest
        // list; the other categories have fewer and in other orders, which only costs a little.
        void read_instrument(Fields& fields, Object& item, InstrumentInfo& out) {
            out.symbol = fields.string(item, "symbol");
            out.contract_type = fields.optional_enum<ContractType>(item, "contractType");
            out.status = fields.enumeration<InstrumentStatus>(item, "status");
            out.base_coin = fields.string(item, "baseCoin");
            out.quote_coin = fields.string(item, "quoteCoin");
            out.launch_time = fields.optional_time(item, "launchTime");
            // "0" for perpetuals, which are never delivered.
            if (const auto delivery = fields.optional_time(item, "deliveryTime"); delivery && delivery->count() != 0) {
                out.delivery_time = delivery;
            }
            out.delivery_fee_rate = fields.optional_decimal(item, "deliveryFeeRate");
            if (const auto scale = fields.optional_integer(item, "priceScale")) {
                if (*scale < 0 || *scale >= DYNAMIC_PRECISION) {
                    fields.fail(ParseErrc::invalid_field, "priceScale");
                } else {
                    out.price_scale = static_cast<FixedPrecision>(*scale);
                }
            }

            if (const auto raw_leverage = fields.optional_object(item, "leverageFilter")) {
                Object leverage(*raw_leverage);
                out.min_leverage = fields.optional_decimal(leverage, "minLeverage");
                out.max_leverage = fields.optional_decimal(leverage, "maxLeverage");
                out.leverage_step = fields.optional_decimal(leverage, "leverageStep");
            }

            if (const auto raw_price = fields.require_object(item, "priceFilter")) {
                Object price(*raw_price);
                out.min_price = fields.optional_decimal(price, "minPrice");
                out.max_price = fields.optional_decimal(price, "maxPrice");
                out.tick_size = fields.decimal(price, "tickSize");
            }

            if (const auto raw_lot = fields.require_object(item, "lotSizeFilter")) {
                Object lot(*raw_lot);
                out.max_order_qty = fields.decimal(lot, "maxOrderQty");
                out.min_order_qty = fields.decimal(lot, "minOrderQty");
                // Spot names the step basePrecision, and the order values minOrderAmt and maxOrderAmt.
                if (const auto step = fields.optional_decimal(lot, "qtyStep")) {
                    out.qty_step = *step;
                } else {
                    out.qty_step = fields.decimal(lot, "basePrecision");
                }
                out.max_market_order_qty = fields.optional_decimal(lot, "maxMktOrderQty");
                out.min_notional = fields.optional_decimal(lot, "minNotionalValue");
                if (!out.min_notional) {
                    out.min_notional = fields.optional_decimal(lot, "minOrderAmt");
                }
                out.max_notional = fields.optional_decimal(lot, "maxOrderAmt");
            }

            if (const auto interval = fields.optional_integer(item, "fundingInterval")) {
                out.funding_interval = std::chrono::minutes(*interval);
            }
            out.settle_coin = fields.optional_string(item, "settleCoin");
            out.upper_funding_rate = fields.optional_decimal(item, "upperFundingRate");
            out.lower_funding_rate = fields.optional_decimal(item, "lowerFundingRate");
            out.option_type = fields.optional_enum<OptionType>(item, "optionsType");
        }

        void read_instruments(Fields& fields, Object& result, InstrumentsPage& out) {
            out.category = fields.enumeration<Category>(result, "category");
            const dom::array list = fields.array(result, "list");
            if (fields.failed()) {
                return;
            }
            out.instruments.reserve(list.size());
            for (const dom::element element: list) {
                const dom::object raw_item = fields.object(element, "list");
                if (fields.failed()) {
                    return;
                }
                Object item(raw_item);
                read_instrument(fields, item, out.instruments.emplace_back());
            }
            out.next_page_cursor = fields.optional_string(result, "nextPageCursor");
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

    std::expected<RestResponse<InstrumentsPage>, ParseError> RestParser::instruments(const std::string_view json) {
        return read_response<InstrumentsPage>(_impl->document, json, read_instruments);
    }
}
