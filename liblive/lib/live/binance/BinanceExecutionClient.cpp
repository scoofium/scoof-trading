#include "BinanceExecutionClient.h"

#include <algorithm>
#include <array>
#include <format>
#include <utility>

#include "adapter/binance/instrument/Symbology.h"
#include "adapter/binance/protocol/Endpoints.h"
#include "adapter/binance/protocol/trade/TradeRequests.h"
#include "adapter/binance/rest/SignedRest.h"
#include "live/binance/details/OrderConverter.h"

namespace scoof::live::binance {
    namespace {
        namespace api = scoof::binance;

        // Binance's codes for a request it may have acted on all the same: an unknown error,
        // "Internal error", "An unexpected response was received from the message bus", and
        // "Timeout waiting for response from backend server", each "execution status unknown".
        constexpr std::array UNKNOWN_OUTCOME_CODES{-1000, -1001, -1006, -1007};
        // "Order does not exist."
        constexpr int NO_SUCH_ORDER = -2013;

        // The result of a query's answer, or why there is none to go by.
        template<typename T>
        [[nodiscard]]
        std::expected<T, std::string> result_of(const std::expected<api::RestResponse<T>, api::ParseError>& parsed, const unsigned status) {
            if (!parsed) {
                return std::unexpected(std::format("unreadable answer, HTTP status {}", status));
            }
            if (!parsed->ok()) {
                return std::unexpected(std::format("{} {}", parsed->code, parsed->msg));
            }
            return parsed->result;
        }

        std::string no_answer(const https::HttpsResult& result) {
            return std::format("no answer: {} ({})", result.error().error.message(), result.error().cause.message());
        }

        [[nodiscard]]
        bool has_binance_instruments(const Instruments& instruments) {
            return std::ranges::any_of(instruments.all(), [](const Instrument& instrument) {
                return adapter::binance::binance_symbol(spec_of(instrument).id()).has_value();
            });
        }
    }

    // One sync: the queries still to answer, and what has been found.
    struct BinanceExecutionClient::SyncRun final {
        // An open order this client did not place.
        struct Foreign final {
            ClientOrderId id;
            std::string symbol;
            std::uint64_t order_id = 0;
        };

        std::uint64_t generation = 0;
        std::size_t pending = 0; // queries yet to be answered
        std::optional<std::string> failure{};
        AccountSync found{};
        std::unordered_set<ClientOrderId> open{}; // of the orders the venue has open
        std::vector<Foreign> foreign{};
    };

    BinanceExecutionClient::BinanceExecutionClient(const io::IOContext& context, adapter::RestSend send, const Instruments& instruments,
                                                   const Currencies& currencies, ExecutionClientConfig config, ExecutionClientCallbacks callbacks):
        RestExecutionClient(adapter::binance::VENUE, context, send, config.feed.clock,
                            {.on_order_event = callbacks.feed.on_order_event, .on_position = callbacks.feed.on_position,
                             .on_funding = callbacks.feed.on_funding, .on_request_failed = std::move(callbacks.on_request_failed)},
                            config.look_up_delays),
        _instruments(instruments),
        _config(std::move(config)),
        _on_synced(std::move(callbacks.on_synced)),
        _on_sync_failed(std::move(callbacks.on_sync_failed)),
        _feed(context, std::move(send), instruments, currencies, _config.feed, [&] {
            // Each login syncs the account, after telling the owner; the first starts the
            // funding polls, from then on.
            adapter::binance::PrivateFeedCallbacks feed = std::move(callbacks.feed);
            feed.on_logged_in = [this, logged_in = std::move(feed.on_logged_in)] {
                if (logged_in) {
                    logged_in();
                }
                if (!_funding_since) {
                    _funding_since = now().since_epoch();
                }
                schedule_funding();
                sync();
            };
            return feed_callbacks(std::move(feed));
        }()) {}

    void BinanceExecutionClient::start() {
        _feed.start();
    }

    void BinanceExecutionClient::stop() {
        _sync_retry.cancel();
        _funding_timer.cancel();
        ++_sync_generation; // drops the answers of a sync under way
        _synced = false;
        _feed.stop();
    }

    void BinanceExecutionClient::submit(const Order& order) {
        const auto symbol = adapter::binance::binance_symbol(order.instrument_id());
        if (_instruments.find(order.instrument_id()) == nullptr || !symbol) {
            return reject_unsent(order.client_order_id(), std::format("{} is no Binance instrument loaded", order.instrument_id().value()));
        }
        const auto request = details::to_place_order(*symbol, order);
        if (!request) {
            return reject_unsent(order.client_order_id(), request.error().detail);
        }
        send_submit(order, signed_by_key(https::HttpMethod::post, api::ORDER_PATH, api::place_order_query(*request)));
    }

    void BinanceExecutionClient::modify(const Order& order, const ModifyOrder& command) {
        const ClientOrderId& id = order.client_order_id();
        const auto symbol = adapter::binance::binance_symbol(order.instrument_id());
        if (!symbol) {
            return refuse_unsent(id, OrderRequest::modify, "not a Binance order");
        }
        const auto request = details::to_modify_order(*symbol, order, command);
        if (!request) {
            return refuse_unsent(id, OrderRequest::modify, request.error().detail);
        }
        send(signed_by_key(https::HttpMethod::put, api::ORDER_PATH, api::modify_order_query(*request)), id, OrderRequest::modify);
    }

    void BinanceExecutionClient::cancel(const Order& order) {
        const ClientOrderId& id = order.client_order_id();
        const auto symbol = adapter::binance::binance_symbol(order.instrument_id());
        if (!symbol) {
            return refuse_unsent(id, OrderRequest::cancel, "not a Binance order");
        }
        const std::string query = api::order_query({.symbol = *symbol, .orig_client_order_id = id.value()});
        send(signed_by_key(https::HttpMethod::delete_, api::ORDER_PATH, query), id, OrderRequest::cancel);
    }

    https::HttpsRequest BinanceExecutionClient::signed_by_key(const https::HttpMethod method, const std::string_view path, const std::string_view query) const {
        return adapter::binance::signed_request(_config.feed.credentials, now().since_epoch(), _config.recv_window, method, path, query);
    }

    RequestAnswer BinanceExecutionClient::read_answer(const https::HttpsResponse& response, OrderRequest) {
        const auto parsed = _parser.order(response.body);
        if (!parsed) {
            return {.reason = std::format("unreadable answer, HTTP status {}", response.status)};
        }
        if (parsed->ok()) {
            const api::Order& order = parsed->result;
            return {.outcome = RequestAnswer::Outcome::taken,
                    .venue_order_id = std::to_string(order.order_id),
                    .ts = order.update_time.count() != 0 ? std::optional(order.update_time) : std::nullopt};
        }
        const bool unknown = response.status >= 500 || std::ranges::contains(UNKNOWN_OUTCOME_CODES, parsed->code);
        return {.outcome = unknown ? RequestAnswer::Outcome::unknown : RequestAnswer::Outcome::refused, .reason = std::format("{} {}", parsed->code, parsed->msg)};
    }

    // ---- Syncing the account ------------------------------------------------------------------

    void BinanceExecutionClient::sync() {
        _synced = false;
        _sync_retry.cancel();
        if (!has_binance_instruments(_instruments)) {
            ++_sync_generation;
            return sync_failed("no Binance instruments are loaded yet");
        }

        auto run = std::make_shared<SyncRun>();
        run->generation = ++_sync_generation;
        run->pending = 4;

        // One-way mode, which the model's net positions are; a hedge-mode account's two sides
        // of a contract are not one position.
        fetch(signed_by_key(https::HttpMethod::get, api::POSITION_MODE_PATH), [this, run](const https::HttpsResult& result) {
            if (!result) {
                return part_synced(run, no_answer(result));
            }
            const auto mode = result_of(_parser.position_mode(result->body), result->status);
            if (!mode) {
                return part_synced(run, std::format("the position mode: {}", mode.error()));
            }
            if (mode->dual_side_position) {
                return part_synced(run, "the account is in hedge mode; this client trades in one-way mode only");
            }
            part_synced(run, std::nullopt);
        });

        fetch(signed_by_key(https::HttpMethod::get, api::POSITION_RISK_PATH), [this, run](const https::HttpsResult& result) {
            if (!result) {
                return part_synced(run, no_answer(result));
            }
            const auto risks = result_of(_parser.positions(result->body), result->status);
            if (!risks) {
                return part_synced(run, std::format("the positions: {}", risks.error()));
            }
            const auto ts = now();
            std::unordered_set<InstrumentId> listed;
            for (const api::PositionRisk& risk: risks->positions) {
                if (const auto snapshot = _feed.tracker().on_position(risk, ts)) {
                    listed.insert(snapshot->instrument_id);
                    ++run->found.positions;
                    deliver(*snapshot);
                }
            }
            // Binance lists only the positions open: one the tracker holds, not listed, was
            // closed while the stream was down, and is reported flat, for the engine to check
            // its own against.
            for (const Instrument& instrument: _instruments.all()) {
                const InstrumentId& id = spec_of(instrument).id();
                const Position* position = _feed.tracker().position(id);
                const auto symbol = adapter::binance::binance_symbol(id);
                if (position == nullptr || position->quantity().raw() == 0 || listed.contains(id) || !symbol) {
                    continue;
                }
                const api::PositionRisk flat{.symbol = std::string(*symbol), .amount = protocol::Decimal(0, 0), .entry_price = protocol::Decimal(0, 0)};
                if (const auto snapshot = _feed.tracker().on_position(flat, ts)) {
                    ++run->found.positions;
                    deliver(*snapshot);
                }
            }
            part_synced(run, std::nullopt);
        });

        // The stream sends a balance only as it changes.
        fetch(signed_by_key(https::HttpMethod::get, api::BALANCE_PATH), [this, run](const https::HttpsResult& result) {
            if (!result) {
                return part_synced(run, no_answer(result));
            }
            const auto assets = result_of(_parser.balances(result->body), result->status);
            if (!assets) {
                return part_synced(run, std::format("the balances: {}", assets.error()));
            }
            const std::vector<AccountBalance> balances = _feed.tracker().on_balances(assets->balances);
            run->found.balances += balances.size();
            deliver(balances);
            part_synced(run, std::nullopt);
        });

        fetch(signed_by_key(https::HttpMethod::get, api::OPEN_ORDERS_PATH), [this, run](const https::HttpsResult& result) {
            if (!result) {
                return part_synced(run, no_answer(result));
            }
            const auto orders = result_of(_parser.orders(result->body), result->status);
            if (!orders) {
                return part_synced(run, std::format("the open orders: {}", orders.error()));
            }
            const auto ts = now();
            for (const api::Order& order: orders->orders) {
                const auto id = adapter::binance::ExecutionTracker::client_order_id(order);
                if (!id) {
                    continue;
                }
                ++run->found.open_orders;
                run->open.insert(*id);
                if (_feed.tracker().order(*id) == nullptr) {
                    run->foreign.push_back({.id = *id, .symbol = order.symbol, .order_id = order.order_id});
                }
                deliver(_feed.tracker().on_order(order, ts));
            }
            part_synced(run, std::nullopt);
        });
    }

    void BinanceExecutionClient::part_synced(const std::shared_ptr<SyncRun>& run, std::optional<std::string> error) {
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

    void BinanceExecutionClient::finish_sync(const std::shared_ptr<SyncRun>& run) {
        if (run->failure) {
            return sync_failed(*run->failure);
        }
        AccountSync found = run->found;
        found.foreign_orders = run->foreign.size();

        // Its own orders Binance has, but not open: closed while the stream was down. Those not
        // yet answered are left to their answers, and their follow-ups.
        std::vector<const Order*> closed;
        for (const Order* order: _feed.tracker().open_orders()) {
            if (order->venue_order_id() && !run->open.contains(order->client_order_id()) && adapter::binance::binance_symbol(order->instrument_id())) {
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
                // By Binance's id: the client id, if any, was given elsewhere.
                const std::string query = api::order_query({.symbol = order.symbol, .order_id = order.order_id});
                send(signed_by_key(https::HttpMethod::delete_, api::ORDER_PATH, query), order.id, OrderRequest::cancel);
                ++found.foreign_canceled;
            }
        }

        _synced = true;
        if (_on_synced) {
            _on_synced(found);
        }
    }

    void BinanceExecutionClient::sync_failed(const std::string_view reason) {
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

    void BinanceExecutionClient::look_up(const Order& order, LookUpDone done) {
        const auto symbol = adapter::binance::binance_symbol(order.instrument_id());
        if (!symbol) {
            loop().post([done = std::move(done)]() mutable { done(LookUp::failed, "not a Binance order"); });
            return;
        }
        const std::string query = api::order_query({.symbol = *symbol, .orig_client_order_id = order.client_order_id().value()});
        fetch(signed_by_key(https::HttpMethod::get, api::ORDER_PATH, query), [this, done = std::move(done)](const https::HttpsResult& result) mutable {
            if (!result) {
                return done(LookUp::failed, no_answer(result));
            }
            auto parsed = _parser.order(result->body);
            if (parsed && !parsed->ok() && parsed->code == NO_SUCH_ORDER) {
                return done(LookUp::absent, "Binance has no such order");
            }
            auto order = result_of(parsed, result->status);
            if (!order) {
                return done(LookUp::failed, std::move(order.error()));
            }
            found(std::move(*order), std::move(done));
        });
    }

    void BinanceExecutionClient::found(api::Order order, LookUpDone done) {
        const auto id = adapter::binance::ExecutionTracker::client_order_id(order);
        if (order.executed_quantity.raw() == 0 || !id) {
            deliver(_feed.tracker().on_order(order, now()));
            return done(LookUp::found, {});
        }
        const std::string query = api::user_trades_query(order.symbol, order.order_id);
        fetch(signed_by_key(https::HttpMethod::get, api::USER_TRADES_PATH, query),
              [this, id = *id, order = std::move(order), done = std::move(done)](const https::HttpsResult& result) mutable {
                  if (!result) {
                      return done(LookUp::failed, std::format("its fills: {}", no_answer(result)));
                  }
                  const auto trades = result_of(_parser.account_trades(result->body), result->status);
                  if (!trades) {
                      return done(LookUp::failed, std::format("its fills: {}", trades.error()));
                  }
                  const auto ts = now();
                  for (const api::AccountTrade& trade: trades->trades) {
                      deliver(_feed.tracker().on_trade(trade, id, ts));
                  }
                  deliver(_feed.tracker().on_order(order, ts));
                  done(LookUp::found, {});
              });
    }

    // ---- Funding ----------------------------------------------------------------------------------

    void BinanceExecutionClient::schedule_funding() {
        // Not while the feed is down, stopped or not: the next login schedules them again.
        if (_config.funding_poll.count() <= 0 || _funding_polling || _funding_timer.pending() || !_feed.connected()) {
            return;
        }
        _funding_timer = loop().after(_config.funding_poll, [this] { poll_funding(); });
    }

    void BinanceExecutionClient::poll_funding() {
        _funding_polling = true;
        const std::string query = api::income_query(api::FUNDING_FEE, *_funding_since);
        fetch(signed_by_key(https::HttpMethod::get, api::INCOME_PATH, query), [this](const https::HttpsResult& result) {
            const auto page = result ? result_of(_parser.incomes(result->body), result->status) : std::unexpected(no_answer(result));
            if (!page) {
                count_funding_poll(false);
                _funding_polling = false;
                return schedule_funding(); // the same entries, the next time
            }
            if (apply_funding(page->entries)) {
                return poll_funding();
            }
            count_funding_poll(true);
            _funding_polling = false;
            schedule_funding();
        });
    }

    bool BinanceExecutionClient::apply_funding(const std::vector<api::Income>& incomes) {
        // Oldest first, from _funding_since on.
        const auto since = *_funding_since;
        const auto ts = now();
        for (const api::Income& income: incomes) {
            if (income.income_type != api::FUNDING_FEE || income.time < since || _funding_applied.contains(income.tran_id)) {
                continue; // of another kind, before the client started, or applied already
            }
            if (income.time > *_funding_since) {
                // Later than any applied: those of the times before will not come again.
                _funding_since = income.time;
                _funding_applied.clear();
            }
            _funding_applied.insert(income.tran_id);
            if (const auto payment = _feed.tracker().on_funding(income, ts)) {
                deliver(*payment);
            }
        }
        // A full page may have more behind it: asked for from its newest time, unless all of it
        // was of one time, whose others would never come.
        return incomes.size() == scoof::binance::MAX_INCOMES && *_funding_since > since;
    }
}
