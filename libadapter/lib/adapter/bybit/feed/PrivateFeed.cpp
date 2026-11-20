#include "adapter/bybit/feed/PrivateFeed.h"

#include <utility>
#include <variant>

#include "adapter/bybit/feed/Streams.h"
#include "adapter/bybit/protocol/Requests.h"

namespace scoof::adapter::bybit {
    namespace api = scoof::bybit;

    PrivateFeed::PrivateFeed(const io::IOContext& context, const Instruments& instruments, const Currencies& currencies, PrivateFeedConfig config,
                             PrivateFeedCallbacks callbacks):
        _config(std::move(config)),
        _callbacks(std::move(callbacks)),
        _tracker(instruments, currencies),
        _connection(context, _config.endpoint ? *_config.endpoint : private_stream_endpoint(_config.environment), private_stream_protocol([this] { return login(); }),
                    {
                        .on_connected = [this] {
                            if (_callbacks.on_logged_in) {
                                _callbacks.on_logged_in();
                            }
                        },
                        .on_message = [this](const std::string_view frame) { on_message(frame); },
                        .on_disconnected = [this](const ws::WSCloseInfo& info, const std::chrono::milliseconds retry_in) {
                            ++_stats.disconnects;
                            if (_callbacks.on_disconnected) {
                                _callbacks.on_disconnected(info, retry_in);
                            }
                        },
                        .on_refused = [this](const std::string_view topic) {
                            if (_callbacks.on_refused) {
                                _callbacks.on_refused(topic);
                            }
                        },
                    },
                    _config.stream) {
        for (const std::string& topic: _config.topics) {
            _connection.subscribe(topic);
        }
    }

    void PrivateFeed::start() {
        _connection.start();
    }

    void PrivateFeed::stop() {
        _connection.stop();
    }

    std::string PrivateFeed::login() const {
        const auto expires = adapter::now(_config.clock) + _config.auth_window;
        return api::auth(_config.credentials.key, _config.credentials.secret, expires.since_epoch());
    }

    void PrivateFeed::on_message(const std::string_view frame) {
        ++_stats.messages;
        auto message = _parser.parse(frame);
        if (!message) {
            ++_stats.unreadable;
            return;
        }
        const auto ts_local = adapter::now(_config.clock);

        if (const auto* answer = std::get_if<api::OpResponse>(&*message)) {
            on_answer(*answer);
        } else if (const auto* orders = std::get_if<api::OrderUpdate>(&*message)) {
            for (const api::Order& order: orders->data) {
                deliver(_tracker.on_order(order, ts_local));
            }
        } else if (const auto* executions = std::get_if<api::ExecutionUpdate>(&*message)) {
            for (const api::Execution& execution: executions->data) {
                if (!ExecutionTracker::is_funding(execution)) {
                    deliver(_tracker.on_execution(execution, ts_local));
                } else if (const auto payment = _tracker.on_funding(execution, ts_local)) {
                    ++_stats.funding;
                    if (_callbacks.on_funding) {
                        _callbacks.on_funding(*payment);
                    }
                }
            }
        } else if (const auto* positions = std::get_if<api::PositionUpdate>(&*message)) {
            for (const api::Position& position: positions->data) {
                const auto snapshot = _tracker.on_position(position, ts_local);
                if (snapshot) {
                    ++_stats.positions;
                    if (_callbacks.on_position) {
                        _callbacks.on_position(*snapshot);
                    }
                }
            }
        } else if (const auto* wallets = std::get_if<api::WalletUpdate>(&*message)) {
            for (const api::Wallet& wallet: wallets->data) {
                ++_stats.balances;
                if (_callbacks.on_account_balances) {
                    _callbacks.on_account_balances(_tracker.on_wallet(wallet));
                }
                if (_callbacks.on_balances) {
                    _callbacks.on_balances(wallet);
                }
            }
        }
    }

    void PrivateFeed::on_answer(const api::OpResponse& answer) {
        if (answer.op == "auth") {
            if (answer.success) {
                ++_stats.logins;
                _connection.logged_in(); // calls on_logged_in
                return;
            }
            ++_stats.login_failures;
            _connection.stop();
            if (_callbacks.on_login_failed) {
                _callbacks.on_login_failed(answer.ret_msg);
            }
        } else if (answer.op == "subscribe" && !answer.success) {
            ++_stats.rejected;
            // Bybit refuses the whole frame for a topic it has not.
            _connection.refused(answer.req_id);
        }
    }

    void PrivateFeed::deliver(const std::vector<OrderEvent>& events) {
        for (const OrderEvent& event: events) {
            ++_stats.order_events;
            if (_callbacks.on_order_event) {
                _callbacks.on_order_event(event);
            }
        }
    }
}
