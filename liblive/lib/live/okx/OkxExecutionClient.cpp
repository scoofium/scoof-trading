#include "OkxExecutionClient.h"

#include <algorithm>
#include <array>
#include <format>
#include <utility>

#include "adapter/okx/instrument/Symbology.h"
#include "adapter/okx/rest/SignedRest.h"
#include "live/okx/details/OrderConverter.h"
#include "protocol/okx/Endpoints.h"
#include "protocol/okx/trade/TradeRequests.h"

namespace scoof::live::okx {
    namespace {
        // OKX's codes for a request it may have acted on all the same: "Service temporarily
        // unavailable", "API endpoint request timeout (does not mean that the request was
        // successful or failed)", "Systems are busy", "System error".
        constexpr std::array UNKNOWN_OUTCOME_CODES{50001, 50004, 50013, 50026};

        RequestAnswer::Outcome failure(const int code, const unsigned status) noexcept {
            const bool unknown = status >= 500 || std::ranges::contains(UNKNOWN_OUTCOME_CODES, code);
            return unknown ? RequestAnswer::Outcome::unknown : RequestAnswer::Outcome::refused;
        }
    }

    OkxExecutionClient::OkxExecutionClient(const io::IOContext& context, adapter::RestSend send, const Instruments& instruments, const Currencies& currencies,
                                           const adapter::okx::ContractSizes& contract_sizes, ExecutionClientConfig config, ExecutionClientCallbacks callbacks):
        // No follow-ups of unknown outcomes: this client cannot look orders up yet.
        RestExecutionClient(adapter::okx::VENUE, context, std::move(send), config.feed.clock,
                            {.on_order_event = callbacks.feed.on_order_event, .on_position = callbacks.feed.on_position,
                             .on_funding = callbacks.feed.on_funding, .on_request_failed = std::move(callbacks.on_request_failed)},
                            {}),
        _instruments(instruments),
        _sizes(contract_sizes),
        _config(std::move(config)),
        _feed(context, instruments, currencies, contract_sizes, _config.feed, feed_callbacks(std::move(callbacks.feed))) {}

    void OkxExecutionClient::start() {
        _feed.start();
    }

    void OkxExecutionClient::stop() {
        _feed.stop();
    }

    void OkxExecutionClient::submit(const Order& order) {
        const Instrument* instrument = _instruments.find(order.instrument_id());
        const auto inst_id = adapter::okx::inst_id(order.instrument_id());
        if (instrument == nullptr || !inst_id) {
            return reject_unsent(order.client_order_id(), std::format("{} is no OKX instrument loaded", order.instrument_id().value()));
        }
        const details::TradeModes modes{.spot = _config.spot_trade_mode, .derivatives = _config.derivatives_trade_mode};
        const auto request = details::to_place_order(*instrument, *inst_id, _sizes, modes, order);
        if (!request) {
            return reject_unsent(order.client_order_id(), request.error().detail);
        }
        send_submit(order, post(scoof::okx::PLACE_ORDER_PATH, scoof::okx::place_order_body(*request)));
    }

    void OkxExecutionClient::modify(const Order& order, const ModifyOrder& command) {
        const ClientOrderId& id = order.client_order_id();
        const auto inst_id = adapter::okx::inst_id(order.instrument_id());
        if (!inst_id) {
            return refuse_unsent(id, OrderRequest::modify, "not an OKX order");
        }
        const auto request = details::to_amend_order(*inst_id, _sizes, order, command);
        if (!request) {
            return refuse_unsent(id, OrderRequest::modify, request.error().detail);
        }
        send(post(scoof::okx::AMEND_ORDER_PATH, scoof::okx::amend_order_body(*request)), id, OrderRequest::modify);
    }

    void OkxExecutionClient::cancel(const Order& order) {
        const ClientOrderId& id = order.client_order_id();
        const auto inst_id = adapter::okx::inst_id(order.instrument_id());
        if (!inst_id) {
            return refuse_unsent(id, OrderRequest::cancel, "not an OKX order");
        }
        send(post(scoof::okx::CANCEL_ORDER_PATH, scoof::okx::cancel_order_body({.inst_id = *inst_id, .cl_ord_id = id.value()})), id, OrderRequest::cancel);
    }

    https::HttpsRequest OkxExecutionClient::post(const std::string_view path, std::string body) const {
        return adapter::okx::signed_request(_config.feed.credentials, _config.feed.demo, now(), https::HttpMethod::post, std::string(path), std::move(body));
    }

    RequestAnswer OkxExecutionClient::read_answer(const https::HttpsResponse& response, OrderRequest) {
        const auto parsed = _parser.order_acks(response.body);
        if (!parsed) {
            return {.reason = std::format("unreadable answer, HTTP status {}", response.status)};
        }
        if (!parsed->data.empty()) {
            const scoof::okx::OrderAck& ack = parsed->data.front();
            if (parsed->ok() && ack.ok()) {
                return {.outcome = RequestAnswer::Outcome::taken, .venue_order_id = ack.ord_id, .ts = ack.ts};
            }
            return {.outcome = failure(ack.s_code, response.status), .reason = std::format("{} {}", ack.s_code, ack.s_msg)};
        }
        if (parsed->ok()) {
            return {.reason = "OKX answered for no order"};
        }
        // Refused as a whole, as for a bad signature or too many requests.
        return {.outcome = failure(parsed->code, response.status), .reason = std::format("{} {}", parsed->code, parsed->msg)};
    }
}
