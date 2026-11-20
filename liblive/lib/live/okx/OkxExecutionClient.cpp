#include "OkxExecutionClient.h"

#include <algorithm>
#include <array>
#include <format>
#include <ranges>
#include <utility>

#include "adapter/okx/instrument/Symbology.h"
#include "adapter/okx/protocol/Endpoints.h"
#include "adapter/okx/protocol/trade/TradeRequests.h"
#include "adapter/okx/rest/SignedRest.h"
#include "live/okx/details/OrderConverter.h"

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
                                           ExecutionClientConfig config, ExecutionClientCallbacks callbacks):
        // No follow-ups of unknown outcomes: this client cannot look orders up yet.
        RestExecutionClient(adapter::okx::VENUE, context, std::move(send), config.feed.clock,
                            {.on_order_event = callbacks.feed.on_order_event, .on_position = callbacks.feed.on_position,
                             .on_funding = callbacks.feed.on_funding, .on_request_failed = std::move(callbacks.on_request_failed)},
                            {}),
        _instruments(instruments),
        _config(std::move(config)),
        _feed(context, instruments, currencies, _config.feed, [&] {
            // The first login starts the funding polls, from then on.
            adapter::okx::PrivateFeedCallbacks feed = std::move(callbacks.feed);
            feed.on_logged_in = [this, logged_in = std::move(feed.on_logged_in)] {
                if (logged_in) {
                    logged_in();
                }
                if (!_funding_since) {
                    _funding_since = now().since_epoch();
                }
                schedule_funding();
            };
            return feed_callbacks(std::move(feed));
        }()) {}

    void OkxExecutionClient::start() {
        _feed.start();
    }

    void OkxExecutionClient::stop() {
        _feed.stop();
        _funding_timer.cancel();
    }

    void OkxExecutionClient::submit(const Order& order) {
        const Instrument* instrument = _instruments.find(order.instrument_id());
        const auto inst_id = adapter::okx::inst_id(order.instrument_id());
        if (instrument == nullptr || !inst_id) {
            return reject_unsent(order.client_order_id(), std::format("{} is no OKX instrument loaded", order.instrument_id().value()));
        }
        const details::TradeModes modes{.spot = _config.spot_trade_mode, .derivatives = _config.derivatives_trade_mode};
        const auto request = details::to_place_order(*instrument, *inst_id, modes, order);
        if (!request) {
            return reject_unsent(order.client_order_id(), request.error().detail);
        }
        send_submit(order, post(scoof::okx::PLACE_ORDER_PATH, scoof::okx::place_order_body(*request)));
    }

    void OkxExecutionClient::modify(const Order& order, const ModifyOrder& command) {
        const ClientOrderId& id = order.client_order_id();
        const Instrument* instrument = _instruments.find(order.instrument_id());
        const auto inst_id = adapter::okx::inst_id(order.instrument_id());
        if (instrument == nullptr || !inst_id) {
            return refuse_unsent(id, OrderRequest::modify, "not an OKX order");
        }
        const auto request = details::to_amend_order(*instrument, *inst_id, order, command);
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
        return adapter::okx::signed_request(_config.feed.credentials, _config.feed.demo, now().since_epoch(), https::HttpMethod::post, std::string(path), std::move(body));
    }

    void OkxExecutionClient::schedule_funding() {
        // Not while the feed is down, stopped or not: the next login schedules them again.
        if (_config.funding_poll.count() <= 0 || _funding_polling || _funding_timer.pending() || !_feed.connected()) {
            return;
        }
        _funding_timer = loop().after(_config.funding_poll, [this] { poll_funding(); });
    }

    void OkxExecutionClient::poll_funding(std::optional<std::string> after, std::vector<scoof::okx::Bill> bills) {
        // OKX's most a page: a full page may have older ones behind it.
        constexpr unsigned PAGE = 100;
        _funding_polling = true;
        const auto target = scoof::okx::bills_target(scoof::okx::InstType::Swap, scoof::okx::FUNDING_BILL_TYPE, _funding_since, after, PAGE);
        auto request = adapter::okx::signed_request(_config.feed.credentials, _config.feed.demo, now().since_epoch(), https::HttpMethod::get, target);
        fetch(std::move(request), [this, bills = std::move(bills)](const https::HttpsResult& result) mutable {
            const auto failed = [this] {
                count_funding_poll(false);
                _funding_polling = false;
                schedule_funding(); // the same bills, the next time
            };
            if (!result) {
                return failed();
            }
            const auto page = _parser.bills(result->body);
            if (!page || !page->ok()) {
                return failed();
            }
            const bool full = page->data.size() == PAGE;
            std::ranges::move(page->data, std::back_inserter(bills));
            if (full) {
                const std::string oldest = bills.back().bill_id;
                return poll_funding(oldest, std::move(bills));
            }
            count_funding_poll(true);
            _funding_polling = false;
            apply_funding(bills);
            schedule_funding();
        });
    }

    void OkxExecutionClient::apply_funding(const std::vector<scoof::okx::Bill>& bills) {
        const auto ts = now();
        for (const scoof::okx::Bill& bill: std::views::reverse(bills)) {
            if (bill.ts < *_funding_since || !_funding_applied.try_emplace(bill.bill_id, bill.ts).second) {
                continue; // before the client started, or applied already
            }
            if (const auto payment = _feed.tracker().on_funding(bill, ts)) {
                deliver(*payment);
            }
        }
        // The next poll asks from the newest bill's time on, which brings that time's again:
        // only those are kept to tell them.
        for (const auto& [id, at]: _funding_applied) {
            _funding_since = std::max(*_funding_since, at);
        }
        std::erase_if(_funding_applied, [this](const auto& applied) { return applied.second < *_funding_since; });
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
