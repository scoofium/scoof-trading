#include "BybitExecutionClient.h"

#include <algorithm>
#include <array>
#include <format>
#include <optional>
#include <utility>

#include "bybit/Endpoints.h"
#include "bybit/SignedRest.h"
#include "bybit/Symbology.h"
#include "bybit/TradeRequests.h"
#include "bybit/details/OrderConverter.h"

namespace scoof::adapter::bybit {
    namespace {
        // Bybit's codes for a request it may have acted on all the same: "Server Timeout", and
        // an internal error.
        constexpr std::array UNKNOWN_OUTCOME_CODES{10000, 10016};
    }

    BybitExecutionClient::BybitExecutionClient(const io::IOContext& context, RestSend send, const Instruments& instruments, ExecutionClientConfig config,
                                               ExecutionClientCallbacks callbacks):
        RestExecutionClient(VENUE, std::move(send), config.feed.clock,
                            {.on_order_event = callbacks.feed.on_order_event, .on_position = callbacks.feed.on_position,
                             .on_request_failed = std::move(callbacks.on_request_failed)}),
        _instruments(instruments),
        _config(std::move(config)),
        _feed(context, instruments, _config.feed, feed_callbacks(std::move(callbacks.feed))) {}

    void BybitExecutionClient::start() {
        _feed.start();
    }

    void BybitExecutionClient::stop() {
        _feed.stop();
    }

    void BybitExecutionClient::submit(const Order& order) {
        const auto symbol = bybit_symbol(order.instrument_id());
        if (_instruments.find(order.instrument_id()) == nullptr || !symbol) {
            return reject_unsent(order.client_order_id(), std::format("{} is no Bybit instrument loaded", order.instrument_id().value()));
        }
        const auto request = details::to_place_order(*symbol, order);
        if (!request) {
            return reject_unsent(order.client_order_id(), request.error());
        }
        send_submit(order, post(scoof::bybit::CREATE_ORDER_PATH, scoof::bybit::place_order_body(*request)));
    }

    void BybitExecutionClient::modify(const Order& order, const ModifyOrder& command) {
        const ClientOrderId& id = order.client_order_id();
        const auto symbol = bybit_symbol(order.instrument_id());
        if (!symbol) {
            return refuse_unsent(id, OrderRequest::modify, "not a Bybit order");
        }
        const auto request = details::to_amend_order(*symbol, order, command);
        if (!request) {
            return refuse_unsent(id, OrderRequest::modify, request.error());
        }
        send(post(scoof::bybit::AMEND_ORDER_PATH, scoof::bybit::amend_order_body(*request)), id, OrderRequest::modify);
    }

    void BybitExecutionClient::cancel(const Order& order) {
        const ClientOrderId& id = order.client_order_id();
        const auto symbol = bybit_symbol(order.instrument_id());
        if (!symbol) {
            return refuse_unsent(id, OrderRequest::cancel, "not a Bybit order");
        }
        const std::string body = scoof::bybit::cancel_order_body({.category = symbol->category, .symbol = symbol->symbol, .order_link_id = id.value()});
        send(post(scoof::bybit::CANCEL_ORDER_PATH, body), id, OrderRequest::cancel);
    }

    https::HttpsRequest BybitExecutionClient::post(const std::string_view path, std::string body) const {
        return signed_request(_config.feed.credentials, now(), _config.recv_window, https::HttpMethod::post, std::string(path), std::move(body));
    }

    RequestAnswer BybitExecutionClient::read_answer(const https::HttpsResponse& response, OrderRequest) {
        const auto parsed = _parser.order_ack(response.body);
        if (!parsed) {
            return {.reason = std::format("unreadable answer, HTTP status {}", response.status)};
        }
        const auto ts = parsed->time.count() != 0 ? std::optional(parsed->time) : std::nullopt;
        if (parsed->ok()) {
            return {.outcome = RequestAnswer::Outcome::taken, .venue_order_id = parsed->result.order_id, .ts = ts};
        }
        const bool unknown = response.status >= 500 || std::ranges::contains(UNKNOWN_OUTCOME_CODES, parsed->ret_code);
        return {.outcome = unknown ? RequestAnswer::Outcome::unknown : RequestAnswer::Outcome::refused,
                .reason = std::format("{} {}", parsed->ret_code, parsed->ret_msg),
                .ts = ts};
    }
}
