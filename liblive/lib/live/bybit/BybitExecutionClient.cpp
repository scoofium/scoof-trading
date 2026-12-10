#include "BybitExecutionClient.h"

#include <algorithm>
#include <array>
#include <format>
#include <unordered_set>
#include <utility>
#include <variant>

#include "adapter/bybit/instrument/Symbology.h"
#include "adapter/bybit/protocol/Endpoints.h"
#include "adapter/bybit/protocol/trade/TradeRequests.h"
#include "adapter/bybit/rest/SignedRest.h"
#include "live/bybit/details/OrderConverter.h"
#include "tools/Overloaded.h"

namespace scoof::live::bybit {
    namespace {
        namespace api = scoof::bybit;

        // Bybit's codes for a request it may have acted on all the same: "Server Timeout", and
        // an internal error.
        constexpr std::array UNKNOWN_OUTCOME_CODES{10000, 10016};

        // The result of a query's answer, or why there is none to go by.
        template<typename T>
        [[nodiscard]]
        std::expected<T, QueryError> result_of(const std::expected<api::RestResponse<T>, api::ParseError>& parsed, const unsigned status) {
            if (!parsed) {
                return std::unexpected(QueryError{QueryErrc::unreadable, std::format("unreadable answer, HTTP status {}", status)});
            }
            if (!parsed->ok()) {
                return std::unexpected(QueryError{QueryErrc::rejected, std::format("{} {}", parsed->ret_code, parsed->ret_msg)});
            }
            return parsed->result;
        }

        std::string no_answer(const https::HttpsResult& result) {
            return std::format("no answer: {} ({})", result.error().error.message(), result.error().cause.message());
        }

        // Where an account's orders and positions are asked for: a category, and the coin its
        // contracts settle in, empty for spot.
        struct Scope final {
            api::Category category = api::Category::Linear;
            std::string settle_coin;

            friend bool operator==(const Scope&, const Scope&) = default;
        };

        // The scopes of the Bybit instruments among `instruments`.
        std::vector<Scope> scopes_of(const Instruments& instruments) {
            std::vector<Scope> out;
            for (const Instrument& instrument: instruments.all()) {
                const auto symbol = adapter::bybit::bybit_symbol(spec_of(instrument).id());
                if (!symbol || symbol->category == api::Category::Option) {
                    continue;
                }
                Scope scope{.category = symbol->category, .settle_coin = {}};
                std::visit(Overloaded{
                    [](const CurrencyPair&) {}, // the spot account's: no settle coin
                    [&](const CryptoPerpetual& perpetual) { scope.settle_coin = std::string(perpetual.settlement_currency().symbol()); },
                }, instrument);
                if (!std::ranges::contains(out, scope)) {
                    out.push_back(std::move(scope));
                }
            }
            return out;
        }
    }

    // One sync: the pages still to come, and what has been found.
    struct BybitExecutionClient::SyncRun final {
        // An open order this client did not place.
        struct Foreign final {
            ClientOrderId id;
            api::Category category = api::Category::Linear;
            std::string symbol;
            std::string order_id;
            std::string order_link_id;
        };

        std::uint64_t generation = 0;
        std::size_t pending = 0; // scopes' fetches yet to finish
        std::optional<std::string> failure{};
        AccountSync found{};
        std::unordered_set<ClientOrderId> open{}; // of the orders the venue has open
        std::vector<Foreign> foreign{};
    };

    // One look-up of an order.
    struct BybitExecutionClient::LookUpRun final {
        api::Category category = api::Category::Linear;
        std::string order_id;      // Bybit's, if known
        std::string order_link_id; // the client id
        LookUpDone done;

        [[nodiscard]]
        api::OrderRef ref() const noexcept {
            return {.order_id = order_id, .order_link_id = order_link_id};
        }
    };

    BybitExecutionClient::BybitExecutionClient(const io::IOContext& context, adapter::RestSend send, const Instruments& instruments, const Currencies& currencies,
                                               ExecutionClientConfig config, ExecutionClientCallbacks callbacks):
        RestExecutionClient(adapter::bybit::VENUE, context, std::move(send), config.feed.clock,
                            {.on_order_event = callbacks.feed.on_order_event, .on_position = callbacks.feed.on_position,
                             .on_funding = callbacks.feed.on_funding, .on_request_failed = std::move(callbacks.on_request_failed)},
                            config.look_up_delays),
        _instruments(instruments),
        _config(std::move(config)),
        _on_synced(std::move(callbacks.on_synced)),
        _on_sync_failed(std::move(callbacks.on_sync_failed)),
        _feed(context, instruments, currencies, _config.feed, [&] {
            // Each login syncs the account, after telling the owner.
            adapter::bybit::PrivateFeedCallbacks feed = std::move(callbacks.feed);
            feed.on_logged_in = [this, logged_in = std::move(feed.on_logged_in)] {
                if (logged_in) {
                    logged_in();
                }
                sync();
            };
            return feed_callbacks(std::move(feed));
        }()) {}

    void BybitExecutionClient::start() {
        _feed.start();
    }

    void BybitExecutionClient::stop() {
        _sync_retry.cancel();
        ++_sync_generation; // drops the answers of a sync under way
        _synced = false;
        _feed.stop();
    }

    void BybitExecutionClient::submit(const Order& order) {
        const auto symbol = adapter::bybit::bybit_symbol(order.instrument_id());
        if (_instruments.find(order.instrument_id()) == nullptr || !symbol) {
            return reject_unsent(order.client_order_id(), std::format("{} is no Bybit instrument loaded", order.instrument_id().value()));
        }
        const auto request = details::to_place_order(*symbol, order);
        if (!request) {
            return reject_unsent(order.client_order_id(), request.error().detail);
        }
        send_submit(order, post(api::CREATE_ORDER_PATH, api::place_order_body(*request)));
    }

    void BybitExecutionClient::modify(const Order& order, const ModifyOrder& command) {
        const ClientOrderId& id = order.client_order_id();
        const auto symbol = adapter::bybit::bybit_symbol(order.instrument_id());
        if (!symbol) {
            return refuse_unsent(id, OrderRequest::modify, "not a Bybit order");
        }
        const auto request = details::to_amend_order(*symbol, order, command);
        if (!request) {
            return refuse_unsent(id, OrderRequest::modify, request.error().detail);
        }
        send(post(api::AMEND_ORDER_PATH, api::amend_order_body(*request)), id, OrderRequest::modify);
    }

    void BybitExecutionClient::cancel(const Order& order) {
        const ClientOrderId& id = order.client_order_id();
        const auto symbol = adapter::bybit::bybit_symbol(order.instrument_id());
        if (!symbol) {
            return refuse_unsent(id, OrderRequest::cancel, "not a Bybit order");
        }
        const std::string body = api::cancel_order_body({.category = symbol->category, .symbol = symbol->symbol, .order_link_id = id.value()});
        send(post(api::CANCEL_ORDER_PATH, body), id, OrderRequest::cancel);
    }

    https::HttpsRequest BybitExecutionClient::post(const std::string_view path, std::string body) const {
        return adapter::bybit::signed_request(_config.feed.credentials, now().since_epoch(), _config.recv_window, https::HttpMethod::post, std::string(path), std::move(body));
    }

    https::HttpsRequest BybitExecutionClient::get(std::string target) const {
        return adapter::bybit::signed_request(_config.feed.credentials, now().since_epoch(), _config.recv_window, https::HttpMethod::get, std::move(target));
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

    void BybitExecutionClient::get_pages(std::function<std::string(std::string_view cursor)> target, ReadPage read, PagesDone done, std::string cursor) {
        auto request = get(target(cursor));
        fetch(std::move(request), [this, target = std::move(target), read = std::move(read), done = std::move(done)](const https::HttpsResult& result) mutable {
            if (!result) {
                return done(no_answer(result));
            }
            auto next = read(*result);
            if (!next) {
                return done(std::move(next.error().detail));
            }
            if (next->empty()) {
                return done(std::nullopt);
            }
            get_pages(std::move(target), std::move(read), std::move(done), std::move(*next));
        });
    }

    // ---- Syncing the account ------------------------------------------------------------------

    void BybitExecutionClient::sync() {
        _synced = false;
        _sync_retry.cancel();
        const std::vector<Scope> scopes = scopes_of(_instruments);
        if (scopes.empty()) {
            ++_sync_generation;
            return sync_failed("no Bybit instruments are loaded yet");
        }

        auto run = std::make_shared<SyncRun>();
        run->generation = ++_sync_generation;
        run->pending = scopes.size() * 2;
        for (const Scope& scope: scopes) {
            const api::Category category = scope.category;
            const std::string coin = scope.settle_coin;
            if (category == api::Category::Spot) {
                // Spot has no positions, only balances, which the wallet topic sends only as they
                // change: one answer, of the whole account.
                get_pages([](const std::string_view /*cursor*/) { return api::wallet_balance_target(); },
                          [this, run](const https::HttpsResponse& response) -> std::expected<std::string, QueryError> {
                              auto balance = result_of(_parser.wallet_balance(response.body), response.status);
                              if (!balance) {
                                  return std::unexpected(std::move(balance.error()));
                              }
                              for (const api::Wallet& wallet: balance->wallets) {
                                  const std::vector<AccountBalance> balances = _feed.tracker().on_wallet(wallet);
                                  run->found.balances += balances.size();
                                  deliver(balances);
                              }
                              return std::string{}; // the last page
                          },
                          [this, run](std::optional<std::string> error) { part_synced(run, std::move(error)); });
            } else {
                get_pages([category, coin](const std::string_view cursor) { return api::positions_target(category, coin, cursor); },
                          [this, run](const https::HttpsResponse& response) -> std::expected<std::string, QueryError> {
                              auto page = result_of(_parser.positions(response.body), response.status);
                              if (!page) {
                                  return std::unexpected(std::move(page.error()));
                              }
                              const auto ts = now();
                              for (const api::Position& position: page->positions) {
                                  if (const auto snapshot = _feed.tracker().on_position(position, ts)) {
                                      ++run->found.positions;
                                      deliver(*snapshot);
                                  }
                              }
                              return std::move(page->next_page_cursor);
                          },
                          [this, run](std::optional<std::string> error) { part_synced(run, std::move(error)); });
            }
            get_pages([category, coin](const std::string_view cursor) { return api::open_orders_target(category, coin, cursor); },
                      [this, run](const https::HttpsResponse& response) -> std::expected<std::string, QueryError> {
                          auto page = result_of(_parser.orders(response.body), response.status);
                          if (!page) {
                              return std::unexpected(std::move(page.error()));
                          }
                          const auto ts = now();
                          for (const api::Order& order: page->orders) {
                              const auto id = adapter::bybit::ExecutionTracker::client_order_id(order);
                              if (!id) {
                                  continue;
                              }
                              ++run->found.open_orders;
                              run->open.insert(*id);
                              if (_feed.tracker().order(*id) == nullptr) {
                                  run->foreign.push_back({.id = *id, .category = order.category, .symbol = order.symbol, .order_id = order.order_id,
                                                          .order_link_id = order.order_link_id});
                              }
                              deliver(_feed.tracker().on_order(order, ts));
                          }
                          return std::move(page->next_page_cursor);
                      },
                      [this, run](std::optional<std::string> error) { part_synced(run, std::move(error)); });
        }
    }

    void BybitExecutionClient::part_synced(const std::shared_ptr<SyncRun>& run, std::optional<std::string> error) {
        if (run->generation != _sync_generation) {
            return; // stopped, or synced again since
        }
        if (error && !run->failure) {
            run->failure = std::move(error);
        }
        if (--run->pending == 0) {
            finish_sync(run);
        }
    }

    void BybitExecutionClient::finish_sync(const std::shared_ptr<SyncRun>& run) {
        if (run->failure) {
            return sync_failed(*run->failure);
        }
        AccountSync found = run->found;
        found.foreign_orders = run->foreign.size();

        // Its own orders Bybit has, but not open: closed while the stream was down. Those not
        // yet answered are left to their answers, and their follow-ups.
        std::vector<const Order*> closed;
        for (const Order* order: _feed.tracker().open_orders()) {
            if (order->venue_order_id() && !run->open.contains(order->client_order_id()) && adapter::bybit::bybit_symbol(order->instrument_id())) {
                closed.push_back(order);
            }
        }
        for (const Order* order: closed) {
            ++found.looked_up;
            const ClientOrderId id = order->client_order_id();
            look_up(*order, [this, id](const LookUp outcome, const std::string& reason) {
                if (outcome != LookUp::found && _on_sync_failed) {
                    _on_sync_failed(std::format("{}, closed while the stream was down, could not be looked up: {}", id.value(), reason));
                }
            });
        }

        if (_config.cancel_foreign_orders) {
            for (const SyncRun::Foreign& order: run->foreign) {
                // By Bybit's id: the link id, if any, was given elsewhere.
                const std::string body = api::cancel_order_body({.category = order.category, .symbol = order.symbol, .order_id = order.order_id});
                send(post(api::CANCEL_ORDER_PATH, body), order.id, OrderRequest::cancel);
                ++found.foreign_canceled;
            }
        }

        _synced = true;
        if (_on_synced) {
            _on_synced(found);
        }
    }

    void BybitExecutionClient::sync_failed(const std::string_view reason) {
        if (_on_sync_failed) {
            _on_sync_failed(reason);
        }
        _sync_retry = loop().after(_config.sync_retry, [this] {
            if (_feed.connected()) {
                sync(); // else the next login does
            }
        });
    }

    // ---- Looking an order up --------------------------------------------------------------------

    void BybitExecutionClient::look_up(const Order& order, LookUpDone done) {
        const auto symbol = adapter::bybit::bybit_symbol(order.instrument_id());
        if (!symbol) {
            loop().post([done = std::move(done)]() mutable { done(LookUp::failed, "not a Bybit order"); });
            return;
        }
        auto run = std::make_shared<LookUpRun>(LookUpRun{
            .category = symbol->category,
            .order_id = order.venue_order_id() ? std::string(order.venue_order_id()->value()) : std::string(),
            .order_link_id = std::string(order.client_order_id().value()),
            .done = std::move(done),
        });
        look_up_in(run, false);
    }

    // Open or lately closed orders first, then the history.
    void BybitExecutionClient::look_up_in(const std::shared_ptr<LookUpRun>& run, const bool history) {
        auto target = history ? api::order_history_target(run->category, run->ref()) : api::order_target(run->category, run->ref());
        fetch(get(std::move(target)), [this, run, history](const https::HttpsResult& result) {
            if (!result) {
                return run->done(LookUp::failed, no_answer(result));
            }
            auto page = result_of(_parser.orders(result->body), result->status);
            if (!page) {
                return run->done(LookUp::failed, std::move(page.error().detail));
            }
            if (!page->orders.empty()) {
                return found(run, std::move(page->orders.front()));
            }
            if (!history) {
                return look_up_in(run, true);
            }
            run->done(LookUp::absent, "Bybit has no such order");
        });
    }

    // Its fills first, which the stream may have missed, then the order as it is: a close waits
    // for the fills Bybit counts.
    void BybitExecutionClient::found(const std::shared_ptr<LookUpRun>& run, scoof::bybit::Order order) {
        const auto apply_order = [this, run, order = std::move(order)] {
            deliver(_feed.tracker().on_order(order, now()));
            run->done(LookUp::found, {});
        };
        const bool filled = order.cum_exec_qty && order.cum_exec_qty->raw() != 0;
        if (!filled) {
            return apply_order();
        }
        const api::Category category = run->category;
        get_pages(
            [category, order_id = run->order_id, link = run->order_link_id](const std::string_view cursor) {
                return api::executions_target(category, {.order_id = order_id, .order_link_id = link}, cursor);
            },
            [this](const https::HttpsResponse& response) -> std::expected<std::string, QueryError> {
                auto page = result_of(_parser.executions(response.body), response.status);
                if (!page) {
                    return std::unexpected(std::move(page.error()));
                }
                const auto ts = now();
                for (const api::Execution& execution: page->executions) {
                    deliver(_feed.tracker().on_execution(execution, ts));
                }
                return std::move(page->next_page_cursor);
            },
            [run, apply_order](std::optional<std::string> error) {
                if (error) {
                    return run->done(LookUp::failed, std::format("its fills: {}", *error));
                }
                apply_order();
            });
    }
}
