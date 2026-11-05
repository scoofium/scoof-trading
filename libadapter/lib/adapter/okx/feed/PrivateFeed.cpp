#include "adapter/okx/feed/PrivateFeed.h"

#include <chrono>
#include <utility>
#include <variant>

#include "adapter/okx/feed/Streams.h"
#include "protocol/okx/Requests.h"

namespace scoof::adapter::okx {
    namespace api = scoof::okx;

    namespace {
        // OKX's code for a subscribe to a channel it has not: it refuses only that one.
        constexpr int UNKNOWN_CHANNEL = 60018;
    }

    PrivateFeed::PrivateFeed(const io::IOContext& context, const Instruments& instruments, const Currencies& currencies, const ContractSizes& contract_sizes,
                             PrivateFeedConfig config, PrivateFeedCallbacks callbacks):
        _config(std::move(config)),
        _callbacks(std::move(callbacks)),
        _tracker(instruments, currencies, contract_sizes),
        _connection(context, _config.endpoint ? *_config.endpoint : private_stream_endpoint(_config.demo), private_stream_protocol([this] { return login(); }),
                    {
                        .on_connected = [this] {
                            if (_callbacks.on_logged_in) {
                                _callbacks.on_logged_in();
                            }
                        },
                        .on_message = [this](const std::string_view frame) { on_message(frame); },
                        .on_disconnected = [this](const ws::WSCloseInfo& info, const std::chrono::milliseconds retry_in) {
                            _awaiting_login = false;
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
        for (const api::ChannelArg& channel: _config.channels) {
            _connection.subscribe(private_topic(channel.channel, channel.inst_type));
        }
    }

    void PrivateFeed::start() {
        _connection.start();
    }

    void PrivateFeed::stop() {
        _awaiting_login = false;
        _connection.stop();
    }

    std::string PrivateFeed::login() {
        _awaiting_login = true;
        const auto timestamp = std::chrono::floor<std::chrono::seconds>(adapter::now(_config.clock).since_epoch());
        return api::login(_config.credentials.key, _config.credentials.secret, _config.credentials.passphrase, timestamp);
    }

    void PrivateFeed::on_message(const std::string_view frame) {
        ++_stats.messages;
        auto message = _parser.parse(frame);
        if (!message) {
            ++_stats.unreadable;
            return;
        }
        const auto ts_local = adapter::now(_config.clock);

        if (const auto* event = std::get_if<api::Event>(&*message)) {
            on_event(*event);
        } else if (const auto* orders = std::get_if<api::OrderUpdate>(&*message)) {
            for (const api::Order& order: orders->data) {
                deliver(_tracker.on_order(order, ts_local));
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
        } else if (const auto* accounts = std::get_if<api::AccountUpdate>(&*message)) {
            for (const api::Account& account: accounts->data) {
                ++_stats.balances;
                if (_callbacks.on_account_balances) {
                    _callbacks.on_account_balances(_tracker.on_account(account));
                }
                if (_callbacks.on_balances) {
                    _callbacks.on_balances(account);
                }
            }
        }
    }

    void PrivateFeed::on_event(const api::Event& event) {
        if (_awaiting_login && (event.event == api::EventType::Login || event.event == api::EventType::Error)) {
            _awaiting_login = false;
            if (!event.ok()) {
                login_failed(event.msg);
                return;
            }
            ++_stats.logins;
            _connection.logged_in(); // calls on_logged_in
            return;
        }
        if (event.ok()) {
            return; // a subscription confirmed, a count of connections, a notice
        }
        ++_stats.rejected;
        if (event.code == UNKNOWN_CHANNEL) {
            _connection.refused(event.id);
        }
    }

    void PrivateFeed::login_failed(const std::string_view reason) {
        ++_stats.login_failures;
        _connection.stop();
        if (_callbacks.on_login_failed) {
            _callbacks.on_login_failed(reason);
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
