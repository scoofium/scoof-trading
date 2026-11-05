#include "live/execution/RestExecutionClient.h"

#include <format>
#include <utility>

namespace scoof::live {
    RestExecutionClient::RestExecutionClient(const std::string_view venue, const io::IOContext& context, adapter::RestSend send, adapter::Clock clock, Listeners listeners,
                                             std::vector<std::chrono::milliseconds> look_up_delays):
        ExecutionClient(venue, venue),
        _context(context),
        _send(std::move(send)),
        _clock(std::move(clock)),
        _listeners(std::move(listeners)),
        _look_up_delays(std::move(look_up_delays)),
        _self(std::make_shared<RestExecutionClient*>(this)) {}

    void RestExecutionClient::reset() {
        _stats = {};
        _stats.forgotten = forget_closed();
    }

    std::size_t RestExecutionClient::forget_closed() {
        return tracker().forget_closed();
    }

    void RestExecutionClient::look_up(const Order&, LookUpDone done) {
        _context.post([done = std::move(done)]() mutable { done(LookUp::failed, "this venue's client cannot look orders up"); });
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
        fetch(std::move(request), [this, id, kind](const https::HttpsResult& result) { on_answer(id, kind, result); });
    }

    void RestExecutionClient::fetch(https::HttpsRequest request, std::move_only_function<void(const https::HttpsResult& result)> done) {
        _send(std::move(request), [self = std::weak_ptr(_self), done = std::move(done)](https::HttpsResult result) mutable {
            if (self.lock()) {
                done(result);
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
            failed(id, kind, std::move(answer.reason), true);
            if (kind == OrderRequest::submit && !_look_up_delays.empty()) {
                follow_up(id, 0);
            }
            return;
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
                const auto ts_local = now();
                apply(OrderAccepted{.client_order_id = id, .venue_order_id = *venue_id, .ts_venue = answer.ts.value_or(ts_local), .ts_local = ts_local});
            }
        }
    }

    void RestExecutionClient::follow_up(const ClientOrderId& id, const std::size_t attempt) {
        // The timers that have fired; never from inside one's callback, which this is not.
        std::erase_if(_follow_ups, [](const auto& entry) { return !entry.second.pending(); });
        _follow_ups.insert_or_assign(id, _context.after(_look_up_delays[attempt], [this, id, attempt] {
            const Order* order = tracker().order(id);
            if (order == nullptr || order->status() != OrderStatus::Submitted) {
                return; // a push told what became of it
            }
            ++_stats.look_ups;
            look_up(*order, [self = std::weak_ptr(_self), id, attempt](const LookUp outcome, std::string reason) {
                if (const auto alive = self.lock()) {
                    (*alive)->on_looked_up(id, attempt, outcome, std::move(reason));
                }
            });
        }));
    }

    void RestExecutionClient::on_looked_up(const ClientOrderId& id, const std::size_t attempt, const LookUp outcome, std::string reason) {
        const Order* order = tracker().order(id);
        if (outcome == LookUp::found || order == nullptr || order->status() != OrderStatus::Submitted) {
            return;
        }
        if (attempt + 1 < _look_up_delays.size()) {
            return follow_up(id, attempt + 1);
        }
        if (outcome == LookUp::absent) {
            // Not there however long after: never placed.
            return reject(id, std::format("{} has no such order, {} look-ups after its answer was lost", this->id(), _look_up_delays.size()), true);
        }
        failed(id, OrderRequest::submit, std::format("still unknown after {} look-ups: {}", _look_up_delays.size(), reason), true);
    }

    void RestExecutionClient::reject(const ClientOrderId& id, std::string reason, const bool tracked) {
        const auto ts = now();
        const OrderEvent event = OrderRejected{.client_order_id = id, .reason = std::move(reason), .ts_venue = ts, .ts_local = ts};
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

    void RestExecutionClient::deliver(const std::vector<OrderEvent>& events) {
        for (const OrderEvent& event: events) {
            deliver(event);
        }
    }

    void RestExecutionClient::deliver(const FundingPayment& payment) {
        if (!handle_funding(payment)) {
            ++_stats.unhandled;
        }
        if (_listeners.on_funding) {
            _listeners.on_funding(payment);
        }
    }

    void RestExecutionClient::deliver(const std::span<const AccountBalance> balances) {
        if (!handle_balances(balances)) {
            ++_stats.unhandled;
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
