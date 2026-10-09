#include "RestExecutionClient.h"

#include <format>
#include <utility>

namespace scoof::adapter {
    RestExecutionClient::RestExecutionClient(const std::string_view venue, RestSend send, Clock clock, Listeners listeners):
        ExecutionClient(venue, venue),
        _send(std::move(send)),
        _clock(std::move(clock)),
        _listeners(std::move(listeners)),
        _self(std::make_shared<RestExecutionClient*>(this)) {}

    void RestExecutionClient::reset() {
        _stats = {};
        _stats.forgotten = forget_closed();
    }

    std::size_t RestExecutionClient::forget_closed() {
        return tracker().forget_closed();
    }

    void RestExecutionClient::send_submit(const Order& order, https::HttpsRequest request) {
        // Before it is sent, so that its pushes, which may come before the answer, are its own.
        if (!tracker().track(order)) {
            return reject_unsent(order.client_order_id(), "an order of this client id is tracked already");
        }
        ++_stats.submits;
        send(std::move(request), order.client_order_id(), OrderRequest::submit);
    }

    void RestExecutionClient::send(https::HttpsRequest request, const ClientOrderId& id, const OrderRequest kind) {
        if (kind == OrderRequest::modify) {
            ++_stats.modifies;
        } else if (kind == OrderRequest::cancel) {
            ++_stats.cancels;
        }
        _send(std::move(request), [self = std::weak_ptr(_self), id, kind](https::HttpsResult result) {
            if (const auto alive = self.lock()) {
                (*alive)->on_answer(id, kind, result);
            }
        });
    }

    void RestExecutionClient::reject_unsent(const ClientOrderId& id, std::string reason) {
        ++_stats.invalid;
        reject(id, std::move(reason), false);
    }

    void RestExecutionClient::refuse_unsent(const ClientOrderId& id, const OrderRequest kind, std::string reason) {
        ++_stats.invalid;
        failed(id, kind, std::move(reason), false);
    }

    std::chrono::milliseconds RestExecutionClient::now() const {
        return adapter::now(_clock);
    }

    void RestExecutionClient::on_answer(const ClientOrderId& id, const OrderRequest kind, const https::HttpsResult& result) {
        RequestAnswer answer = result ? read_answer(*result, kind)
                                      : RequestAnswer{.reason = std::format("no answer: {} ({})", result.error().error.message(), result.error().cause.message())};
        if (answer.outcome == RequestAnswer::Outcome::unknown) {
            ++_stats.unknown;
            return failed(id, kind, std::move(answer.reason), true);
        }
        if (answer.outcome == RequestAnswer::Outcome::refused) {
            ++_stats.refused;
            if (kind == OrderRequest::submit) {
                return reject(id, std::move(answer.reason), true);
            }
            return failed(id, kind, std::move(answer.reason), false);
        }
        // Taken: a placed order is accepted, unless its push said so first; what a modify or
        // cancel does comes with the pushes.
        if (kind == OrderRequest::submit) {
            if (const auto venue_id = VenueOrderId::from(answer.venue_order_id)) {
                const auto ts_init = now();
                apply(OrderAccepted{.client_order_id = id, .venue_order_id = *venue_id, .ts_event = answer.ts.value_or(ts_init), .ts_init = ts_init});
            }
        }
    }

    void RestExecutionClient::reject(const ClientOrderId& id, std::string reason, const bool tracked) {
        const auto ts = now();
        const OrderEvent event = OrderRejected{.client_order_id = id, .reason = std::move(reason), .ts_event = ts, .ts_init = ts};
        if (tracked) {
            return apply(event);
        }
        deliver(event); // only the engine's: the tracker's order of this id, if any, is another
    }

    void RestExecutionClient::failed(const ClientOrderId& id, const OrderRequest kind, std::string reason, const bool outcome_unknown) {
        if (_listeners.on_request_failed) {
            _listeners.on_request_failed(OrderRequestFailure{
                .client_order_id = id,
                .request = kind,
                .reason = std::format("{}: {}", to_string(kind), reason),
                .outcome_unknown = outcome_unknown,
            });
        }
    }

    void RestExecutionClient::apply(const OrderEvent& event) {
        if (tracker().apply(event)) {
            deliver(event);
        }
    }

    void RestExecutionClient::deliver(const OrderEvent& event) {
        if (!handle_event(event)) {
            ++_stats.unhandled;
        }
        if (_listeners.on_order_event) {
            _listeners.on_order_event(event);
        }
    }

    void RestExecutionClient::deliver(const PositionSnapshot& snapshot) {
        if (!handle_snapshot(snapshot)) {
            ++_stats.unhandled;
        }
        if (_listeners.on_position) {
            _listeners.on_position(snapshot);
        }
    }
}
