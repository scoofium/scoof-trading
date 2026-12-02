#include "adapter/binance/feed/PrivateFeed.h"

#include <utility>
#include <variant>

#include "adapter/binance/feed/Streams.h"
#include "adapter/binance/protocol/Endpoints.h"
#include "adapter/binance/rest/SignedRest.h"

namespace scoof::adapter::binance {
    namespace api = scoof::binance;

    namespace {
        // Binance's codes of an API key it does not take: one malformed, and one unknown, or not
        // allowed from this address or for futures. Asking again with it would not help.
        constexpr int KEY_FORMAT_INVALID = -2014;
        constexpr int KEY_REFUSED = -2015;
        // The code of a listen key that is no more, as one kept alive after it expired.
        constexpr int LISTEN_KEY_UNKNOWN = -1125;
    }

    PrivateFeed::PrivateFeed(const io::IOContext& context, RestSend send, const Instruments& instruments, const Currencies& currencies, PrivateFeedConfig config,
                             PrivateFeedCallbacks callbacks):
        _context(context),
        _send(std::move(send)),
        _config(std::move(config)),
        _callbacks(std::move(callbacks)),
        _tracker(instruments, currencies),
        _connection(context, [this](StreamConnection::EndpointHandler done) { find_endpoint(std::move(done)); }, StreamProtocol{},
                    {
                        .on_connected = [this] {
                            ++_stats.logins;
                            keep_alive_later();
                            if (_callbacks.on_logged_in) {
                                _callbacks.on_logged_in();
                            }
                        },
                        .on_message = [this](const std::string_view frame) { on_message(frame); },
                        .on_disconnected = [this](const ws::WSCloseInfo& info, const std::chrono::milliseconds retry_in) {
                            ++_stats.disconnects;
                            _keepalive.cancel();
                            if (_callbacks.on_disconnected) {
                                _callbacks.on_disconnected(info, retry_in);
                            }
                        },
                    },
                    _config.stream) {}

    void PrivateFeed::start() {
        _connection.start();
    }

    void PrivateFeed::stop() {
        _keepalive.cancel();
        _connection.stop();
    }

    void PrivateFeed::find_endpoint(StreamConnection::EndpointHandler done) {
        const std::weak_ptr<char> alive = _alive;
        _send(keyed_request(_config.credentials, https::HttpMethod::post, api::LISTEN_KEY_PATH),
              [this, alive, done = std::move(done)](const https::HttpsResult& result) mutable {
                  if (alive.expired()) {
                      return;
                  }
                  if (!result) {
                      done(std::nullopt);
                      return;
                  }
                  const auto answer = _rest_parser.listen_key(result->body);
                  if (answer && !answer->ok() && (answer->code == KEY_FORMAT_INVALID || answer->code == KEY_REFUSED)) {
                      ++_stats.login_failures;
                      // Stopped first, so that `done` does nothing, and the callback may start
                      // the feed again.
                      _connection.stop();
                      if (_callbacks.on_login_failed) {
                          _callbacks.on_login_failed(answer->msg);
                      }
                      return;
                  }
                  if (!answer || !answer->ok() || answer->result.listen_key.empty()) {
                      // Binance busy, or an answer of something else, as a proxy's: asked again
                      // after the backoff.
                      done(std::nullopt);
                      return;
                  }
                  _listen_key = answer->result.listen_key;
                  done(_config.endpoint ? _config.endpoint(_listen_key) : private_stream_endpoint(_listen_key, _config.environment));
              });
    }

    void PrivateFeed::keep_alive_later() {
        _keepalive = _context.after(_config.keepalive, [this] { keep_alive(); });
    }

    void PrivateFeed::keep_alive() {
        if (!_connection.connected()) {
            return;
        }
        keep_alive_later();
        const std::weak_ptr<char> alive = _alive;
        _send(keyed_request(_config.credentials, https::HttpMethod::put, api::LISTEN_KEY_PATH), [this, alive](const https::HttpsResult& result) {
            if (alive.expired() || !result) {
                // One not kept alive this time may be the next: the key lasts twice the interval.
                return;
            }
            const auto answer = _rest_parser.listen_key(result->body);
            if (answer && !answer->ok() && answer->code == LISTEN_KEY_UNKNOWN) {
                // Expired already, or closed elsewhere: its stream is dead, so connect anew.
                renew();
            }
        });
    }

    void PrivateFeed::renew() {
        // The key is of no more use until the stream closes, which takes a moment.
        _keepalive.cancel();
        _connection.reconnect();
    }

    void PrivateFeed::on_message(const std::string_view frame) {
        ++_stats.messages;
        auto message = _parser.parse(frame);
        if (!message) {
            ++_stats.unreadable;
            return;
        }
        const auto ts_local = adapter::now(_config.clock);

        if (const auto* order = std::get_if<api::OrderUpdate>(&*message)) {
            deliver(_tracker.on_order(*order, ts_local));
        } else if (const auto* account = std::get_if<api::AccountUpdate>(&*message)) {
            on_account(*account, ts_local);
        } else if (const auto* expired = std::get_if<api::ListenKeyExpired>(&*message)) {
            // Nothing more comes on this stream: the key is asked for again, and Binance makes a
            // new one. One of a key before, late, is no reason to leave the stream of this one.
            if (expired->listen_key.empty() || expired->listen_key == _listen_key) {
                renew();
            }
        }
    }

    void PrivateFeed::on_account(const api::AccountUpdate& update, const LocalTime ts_local) {
        for (const api::PositionChange& position: update.positions) {
            if (const auto snapshot = _tracker.on_position(position, VenueTime(update.transaction_time), ts_local)) {
                ++_stats.positions;
                if (_callbacks.on_position) {
                    _callbacks.on_position(*snapshot);
                }
            }
        }
        if (update.balances.empty()) {
            return;
        }
        ++_stats.balances;
        if (_callbacks.on_account_balances) {
            _callbacks.on_account_balances(_tracker.on_balances(update.balances));
        }
        if (_callbacks.on_balances) {
            _callbacks.on_balances(update);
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
