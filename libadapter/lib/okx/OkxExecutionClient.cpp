#include "OkxExecutionClient.h"

#include <algorithm>
#include <array>
#include <format>
#include <utility>

#include "common/Clock.h"
#include "okx/Endpoints.h"
#include "okx/SignedRest.h"
#include "okx/Symbology.h"
#include "okx/TradeRequests.h"
#include "okx/details/OrderConverter.h"

namespace scoof::adapter::okx {
    namespace {
        // OKX's codes for a request it may have acted on all the same: "Service temporarily
        // unavailable", "API endpoint request timeout (does not mean that the request was
        // successful or failed)", "Systems are busy", "System error".
        constexpr std::array UNKNOWN_OUTCOME_CODES{50001, 50004, 50013, 50026};

        bool outcome_unknown(const int code, const unsigned status) noexcept {
            return status >= 500 || std::ranges::contains(UNKNOWN_OUTCOME_CODES, code);
        }

        std::string_view request_name(const OrderRequest request) noexcept {
            switch (request) {
                case OrderRequest::submit:
                    return "submit";
                case OrderRequest::modify:
                    return "modify";
                case OrderRequest::cancel:
                    return "cancel";
            }
            return "request";
        }
    }

    OkxExecutionClient::OkxExecutionClient(const io::IOContext& context, RestSend send, const Instruments& instruments, const Currencies& currencies,
                                           const ContractSizes& contract_sizes, ExecutionClientConfig config, ExecutionClientCallbacks callbacks):
        ExecutionClient(VENUE, VENUE),
        _send(std::move(send)),
        _instruments(instruments),
        _sizes(contract_sizes),
        _config(std::move(config)),
        _callbacks(std::move(callbacks)),
        _feed(context, instruments, currencies, contract_sizes, _config.feed,
              PrivateFeedCallbacks{
                  .on_logged_in = _callbacks.feed.on_logged_in,
                  .on_login_failed = _callbacks.feed.on_login_failed,
                  .on_order_event = [this](const OrderEvent& event) { deliver(event); },
                  .on_position = [this](const PositionSnapshot& snapshot) { deliver(snapshot); },
                  .on_balances = _callbacks.feed.on_balances,
                  .on_disconnected = _callbacks.feed.on_disconnected,
                  .on_refused = _callbacks.feed.on_refused,
              }),
        _self(std::make_shared<OkxExecutionClient*>(this)) {}

    void OkxExecutionClient::start() {
        _feed.start();
    }

    void OkxExecutionClient::stop() {
        _feed.stop();
    }

    void OkxExecutionClient::reset() {
        _stats = {};
        _stats.forgotten = forget_closed();
    }

    std::size_t OkxExecutionClient::forget_closed() {
        return _feed.tracker().forget_closed();
    }

    void OkxExecutionClient::submit(const Order& order) {
        const ClientOrderId& id = order.client_order_id();
        const Instrument* instrument = _instruments.find(order.instrument_id());
        const auto inst_id = okx::inst_id(order.instrument_id());
        if (instrument == nullptr || !inst_id) {
            ++_stats.invalid;
            return reject(id, std::format("{} is no OKX instrument loaded", order.instrument_id().value()), false);
        }
        const details::TradeModes modes{.spot = _config.spot_trade_mode, .derivatives = _config.derivatives_trade_mode};
        const auto request = details::to_place_order(*instrument, *inst_id, _sizes, modes, order);
        if (!request) {
            ++_stats.invalid;
            return reject(id, request.error(), false);
        }
        // Before it is sent, so that its pushes, which may come before the answer, are its own.
        if (!_feed.tracker().track(order)) {
            ++_stats.invalid;
            return reject(id, "an order of this client id is tracked already", false);
        }
        ++_stats.submits;
        post(scoof::okx::PLACE_ORDER_PATH, scoof::okx::place_order_body(*request), id, OrderRequest::submit);
    }

    void OkxExecutionClient::modify(const Order& order, const ModifyOrder& command) {
        const ClientOrderId& id = order.client_order_id();
        const auto inst_id = okx::inst_id(order.instrument_id());
        if (!inst_id) {
            ++_stats.invalid;
            return failed(id, OrderRequest::modify, "not an OKX order", false);
        }
        const auto request = details::to_amend_order(*inst_id, _sizes, order, command);
        if (!request) {
            ++_stats.invalid;
            return failed(id, OrderRequest::modify, request.error(), false);
        }
        ++_stats.modifies;
        post(scoof::okx::AMEND_ORDER_PATH, scoof::okx::amend_order_body(*request), id, OrderRequest::modify);
    }

    void OkxExecutionClient::cancel(const Order& order) {
        const ClientOrderId& id = order.client_order_id();
        const auto inst_id = okx::inst_id(order.instrument_id());
        if (!inst_id) {
            ++_stats.invalid;
            return failed(id, OrderRequest::cancel, "not an OKX order", false);
        }
        ++_stats.cancels;
        post(scoof::okx::CANCEL_ORDER_PATH, scoof::okx::cancel_order_body({.inst_id = *inst_id, .cl_ord_id = id.value()}), id, OrderRequest::cancel);
    }

    void OkxExecutionClient::post(const std::string_view path, std::string body, const ClientOrderId& id, const OrderRequest request) {
        const auto& feed = _config.feed;
        _send(signed_request(feed.credentials, feed.demo, now(), https::HttpMethod::post, std::string(path), std::move(body)),
              [self = std::weak_ptr(_self), id, request](https::HttpsResult result) {
                  if (const auto alive = self.lock()) {
                      (*alive)->on_answer(id, request, result);
                  }
              });
    }

    void OkxExecutionClient::on_answer(const ClientOrderId& id, const OrderRequest request, const https::HttpsResult& result) {
        Answer answer = read(result);
        if (answer.outcome == Answer::Outcome::unknown) {
            ++_stats.unknown;
            return failed(id, request, std::move(answer.reason), true);
        }
        if (answer.outcome == Answer::Outcome::refused) {
            ++_stats.refused;
            if (request == OrderRequest::submit) {
                return reject(id, std::move(answer.reason), true);
            }
            return failed(id, request, std::move(answer.reason), false);
        }
        // Taken: a placed order is accepted, unless its push said so first; what a modify or
        // cancel does comes with the pushes.
        if (request == OrderRequest::submit) {
            if (const auto venue_id = VenueOrderId::from(answer.ord_id)) {
                const auto ts_init = now();
                apply(OrderAccepted{.client_order_id = id, .venue_order_id = *venue_id, .ts_event = answer.ts.value_or(ts_init), .ts_init = ts_init});
            }
        }
    }

    OkxExecutionClient::Answer OkxExecutionClient::read(const https::HttpsResult& result) {
        if (!result) {
            return {.reason = std::format("no answer: {} ({})", result.error().error.message(), result.error().cause.message())};
        }
        const auto response = _parser.order_acks(result->body);
        if (!response) {
            return {.reason = std::format("unreadable answer, HTTP status {}", result->status)};
        }
        if (!response->data.empty()) {
            const scoof::okx::OrderAck& ack = response->data.front();
            if (response->ok() && ack.ok()) {
                return {.outcome = Answer::Outcome::taken, .ord_id = ack.ord_id, .ts = ack.ts};
            }
            return {.outcome = outcome_unknown(ack.s_code, result->status) ? Answer::Outcome::unknown : Answer::Outcome::refused,
                    .reason = std::format("{} {}", ack.s_code, ack.s_msg)};
        }
        if (response->ok()) {
            return {.reason = "OKX answered for no order"};
        }
        // Refused as a whole, as for a bad signature or too many requests.
        return {.outcome = outcome_unknown(response->code, result->status) ? Answer::Outcome::unknown : Answer::Outcome::refused,
                .reason = std::format("{} {}", response->code, response->msg)};
    }

    void OkxExecutionClient::reject(const ClientOrderId& id, std::string reason, const bool tracked) {
        const auto ts = now();
        const OrderEvent event = OrderRejected{.client_order_id = id, .reason = std::move(reason), .ts_event = ts, .ts_init = ts};
        if (tracked) {
            return apply(event);
        }
        deliver(event); // only the engine's: the tracker's order of this id, if any, is another
    }

    void OkxExecutionClient::failed(const ClientOrderId& id, const OrderRequest request, std::string reason, const bool outcome_unknown) {
        if (_callbacks.on_request_failed) {
            _callbacks.on_request_failed(OrderRequestFailure{
                .client_order_id = id,
                .request = request,
                .reason = std::format("{}: {}", request_name(request), reason),
                .outcome_unknown = outcome_unknown,
            });
        }
    }

    void OkxExecutionClient::apply(const OrderEvent& event) {
        if (_feed.tracker().apply(event)) {
            deliver(event);
        }
    }

    void OkxExecutionClient::deliver(const OrderEvent& event) {
        if (!handle_event(event)) {
            ++_stats.unhandled;
        }
        if (_callbacks.feed.on_order_event) {
            _callbacks.feed.on_order_event(event);
        }
    }

    void OkxExecutionClient::deliver(const PositionSnapshot& snapshot) {
        if (!handle_snapshot(snapshot)) {
            ++_stats.unhandled;
        }
        if (_callbacks.feed.on_position) {
            _callbacks.feed.on_position(snapshot);
        }
    }

    std::chrono::milliseconds OkxExecutionClient::now() const {
        return adapter::now(_config.feed.clock);
    }
}
