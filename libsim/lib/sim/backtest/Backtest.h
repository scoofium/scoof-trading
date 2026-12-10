#pragma once

#include <algorithm>
#include <cassert>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "engine/data/DataEngine.h"
#include "engine/execution/ExecutionEngine.h"
#include "engine/node/Node.h"
#include "engine/risk/RiskEngine.h"
#include "engine/strategy/Strategy.h"
#include "engine/strategy/StrategyContext.h"
#include "engine/time/ManualClock.h"
#include "model/DataTraits.h"
#include "model/book/OrderBookDeltas.h"
#include "model/funding/FundingRate.h"
#include "model/instrument/Instruments.h"
#include "model/order/event/OrderEvent.h"
#include "model/order/event/OrderFilled.h"
#include "model/position/Position.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"
#include "sim/backtest/BacktestConfig.h"
#include "sim/backtest/BacktestResult.h"
#include "sim/backtest/EquityPoint.h"
#include "sim/backtest/RoundTrips.h"
#include "sim/backtest/VenueResult.h"
#include "sim/data/BacktestDataClient.h"
#include "sim/data/DataSource.h"
#include "sim/data/VectorSource.h"
#include "sim/exchange/SimulatedExchange.h"

namespace scoof::sim {
    // Runs strategies over past market data, as they would have run live: the same strategies,
    // on the same Node of engines as live::LiveNode runs, but on a ManualClock that the data
    // moves, and with SimulatedExchanges for venues.
    //
    // Set it up with the venues, by add_venue() or as SimVenues attached to node(), the data and
    // the strategies, made with context(), then run() it, once. For each item, in time order
    // (that of the source added first, of items of one time), run() moves the clock to its
    // time, firing the timers due, gives it to the venues, which work their orders against it,
    // and then publishes it through the data engine to the strategies. So what a strategy does on seeing an item trades against the market as the
    // item left it, never before; and an order resting on the venue trades on what comes next.
    //
    // Each venue's equity curve has a point at the start, after each fill, at each funding
    // charge, at its funding time, every BacktestConfig::equity_every, and at the end.
    //
    // Of the thread that runs it, which its clock's timers, its venues and its strategies are
    // all of.
    //
    // The data engine's clients are the node's InternalBars, with bars among Ts, which builds
    // bars from the ticks, and a BacktestDataClient, the default, which answers history
    // requests from the newest BacktestConfig::history items replayed so far.
    template<MarketData... Ts>
    class Backtest final {
    public:
        using Data = std::variant<Ts...>;
        using Engine = DataEngine<Ts...>;
        using Bus = typename Engine::Bus;
        using Context = StrategyContext<Ts...>;
        using Strategy = scoof::Strategy<Ts...>;

        explicit Backtest(Instruments instruments, BacktestConfig config = {}):
            _config(std::move(config)),
            _node(_clock, {.risk = _config.risk, .data = _config.data}, std::move(instruments)) {
            auto history = std::make_unique<BacktestDataClient<Ts...>>(_config.history);
            _history = history.get();
            // The node has no client of its id yet, so the engine takes it, and routes to it.
            [[maybe_unused]] const auto registered = _node.data().register_client(std::move(history));
            assert(registered && "the engine refused the backtest's history client");
            [[maybe_unused]] const auto routed = _node.data().set_default_client(BacktestDataClient<Ts...>::ID);
            assert(routed && "the engine refused the backtest's history client as its default");
            _listening = _node.execution().listen_all({
                .on_event = [this](const Order& /*order*/, const OrderEvent& event) {
                    if (const auto* fill = std::get_if<OrderFilled>(&event)) {
                        _fills.push_back(*fill);
                    }
                },
                .on_position = [this](const Position& position) { _positions.insert_or_assign(std::string(position.instrument_id().value()), position); },
            });
        }

        Backtest(const Backtest&) = delete;
        Backtest& operator=(const Backtest&) = delete;

        // ---- Setting up ---------------------------------------------------------------------

        // The engines and the strategies it runs: what a Venue attaches to, a SimVenue of this
        // backtest.
        [[nodiscard]]
        Node<Ts...>& node() noexcept {
            return _node;
        }

        // A simulated venue for the instruments of `venue`, given the data replayed to work its
        // orders against; null if there is one already. What a SimVenue adds when attached.
        SimulatedExchange* add_venue(const std::string_view venue, SimulatedExchangeConfig config = {}) {
            SimulatedExchange* added = _node.add_execution_client(std::make_unique<SimulatedExchange>(venue, _node.instruments(), _clock, std::move(config)));
            if (added != nullptr) {
                _venues.push_back(added);
            }
            return added;
        }

        void add_data(std::unique_ptr<DataSource<Ts...>> source) {
            _sources.push_back(std::move(source));
        }

        void add_data(std::vector<Data> items) {
            add_data(std::make_unique<VectorSource<Ts...>>(std::move(items)));
        }

        // Takes `strategy`, made with context(), to start with the others.
        Strategy& add_strategy(std::unique_ptr<Strategy> strategy) {
            return _node.add_strategy(std::move(strategy));
        }

        // What a strategy of this backtest is made with.
        [[nodiscard]]
        Context context() noexcept {
            return _node.context();
        }

        // ---- Running ------------------------------------------------------------------------

        // Replays the data, as above, and starts the strategies at the start, and stops them at
        // the end. Once: the sources are spent.
        BacktestResult run() {
            // The venues are ready as soon as started, so the engines start together; they
            // refuse only if run again, when there is no data left to replay.
            static_cast<void>(_node.start_data());
            static_cast<void>(_node.start_execution());

            BacktestResult result;
            bool started = false;
            const auto start_strategies = [&](const std::chrono::milliseconds at) {
                _clock.advance_to(at);
                result.start = _clock.now().since_epoch();
                started = true;
                sample(result.start); // what the accounts start with
                _next_sample = result.start + _config.equity_every;
                static_cast<void>(_node.start_strategies());
            };

            std::vector<std::optional<Data>> heads;
            heads.reserve(_sources.size());
            for (const auto& source: _sources) {
                heads.push_back(source->next());
            }
            while (true) {
                std::size_t pick = heads.size();
                for (std::size_t i = 0; i < heads.size(); ++i) {
                    if (heads[i] && (pick == heads.size() || time_of(*heads[i]) < time_of(*heads[pick]))) {
                        pick = i;
                    }
                }
                if (pick == heads.size()) {
                    break;
                }
                Data item = std::move(*heads[pick]);
                heads[pick] = _sources[pick]->next();
                const auto at = time_of(item).since_epoch();
                if (_config.end && at > *_config.end) {
                    break; // the earliest left: all the rest are later
                }
                if (!started && (!_config.start || at >= *_config.start)) {
                    start_strategies(_config.start.value_or(at));
                }
                replay(std::move(item), started);
                ++result.items;
                if (started) {
                    value_accounts(at);
                }
            }
            if (!started) {
                start_strategies(_config.start.value_or(_clock.now().since_epoch()));
            }
            if (_config.end) {
                _clock.advance_to(*_config.end);
                value_funding(); // charged on the way, with no item after it
            }

            _node.stop();
            result.end = _clock.now().since_epoch();
            sample(result.end); // as the strategies left the accounts
            collect(result);
            return result;
        }

        // ---- What it runs on ----------------------------------------------------------------

        [[nodiscard]]
        ManualClock& clock() noexcept {
            return _clock;
        }

        [[nodiscard]]
        Engine& data() noexcept {
            return _node.data();
        }

        [[nodiscard]]
        Bus& bus() noexcept {
            return _node.bus();
        }

        [[nodiscard]]
        ExecutionEngine& execution() noexcept {
            return _node.execution();
        }

        // Null without a risk configuration.
        [[nodiscard]]
        RiskEngine* risk() noexcept {
            return _node.risk();
        }

        [[nodiscard]]
        const Instruments& instruments() const noexcept {
            return _node.instruments();
        }

    private:
        // The history takes `item` over, and the strategies are given it from there, so that it
        // is copied no more than the engine's cache does.
        void replay(Data&& item, const bool publish) {
            // A backtest takes data to arrive as it happens, so that the clock here is the venue's.
            _clock.advance_to(time_of(item).since_epoch());
            // Funding a venue charged at a time passed on the way, on its timers, is valued
            // there, before the item moves the market.
            if (publish) {
                value_funding();
            }
            std::visit([&](const auto& typed) {
                using T = std::decay_t<decltype(typed)>;
                if constexpr (std::is_same_v<T, QuoteTick> || std::is_same_v<T, TradeTick> || std::is_same_v<T, OrderBookDeltas>
                              || std::is_same_v<T, FundingRate>) {
                    for (SimulatedExchange* venue: _venues) {
                        venue->process(typed);
                    }
                }
            }, item);
            const Data& kept = _history->record(std::move(item));
            if (publish) {
                static_cast<void>(_node.data().process(kept));
            }
        }

        // Values the accounts after an item at `at`, if a fill or funding changed them, or it is
        // time.
        void value_accounts(const std::chrono::milliseconds at) {
            const bool filled = _fills.size() != _fills_valued || funding_charged() != _funding_valued;
            const bool due = _config.equity_every.count() > 0 && at >= _next_sample;
            if (!filled && !due) {
                return;
            }
            if (due) {
                // On from this one, however many intervals a quiet market skipped.
                _next_sample = at + _config.equity_every;
            }
            sample(at);
        }

        // Values the accounts at the time of the last funding charged, if any was since they
        // were last valued: what a venue charges on its timers, as the clock passes the time.
        void value_funding() {
            if (funding_charged() != _funding_valued) {
                sample(last_funding());
            }
        }

        // Adds a point at `at` to each venue's equity curve, for each currency it holds; a
        // second at one time replaces the first, so that a time has the account as it was left.
        void sample(const std::chrono::milliseconds at) {
            _fills_valued = _fills.size();
            _funding_valued = funding_charged();
            _equity.resize(_venues.size());
            for (std::size_t i = 0; i < _venues.size(); ++i) {
                for (const auto& [currency, balance]: _venues[i]->account().balances()) {
                    const auto equity = _venues[i]->equity(currency);
                    if (!equity) {
                        continue; // a position with no price to value it at yet
                    }
                    // The points of this time are the curve's last; one of them may be this currency's.
                    std::vector<EquityPoint>& curve = _equity[i];
                    auto point = curve.rbegin();
                    while (point != curve.rend() && point->ts == at && point->currency != currency) {
                        ++point;
                    }
                    if (point != curve.rend() && point->ts == at) {
                        point->balance = balance;
                        point->equity = *equity;
                    } else {
                        curve.push_back(EquityPoint{.ts = at, .currency = currency, .balance = balance, .equity = *equity});
                    }
                }
            }
        }

        // Funding charged or paid on every venue so far.
        [[nodiscard]]
        std::uint64_t funding_charged() const noexcept {
            std::uint64_t charged = 0;
            for (const SimulatedExchange* venue: _venues) {
                charged += venue->stats().funding_payments;
            }
            return charged;
        }

        // The funding time of the last funding charged on any venue.
        [[nodiscard]]
        std::chrono::milliseconds last_funding() const noexcept {
            std::chrono::milliseconds latest{};
            for (const SimulatedExchange* venue: _venues) {
                latest = std::max(latest, venue->last_funding().value_or(latest));
            }
            return latest;
        }

        void collect(BacktestResult& result) {
            result.fills = _fills;
            result.trades = round_trips(_fills, _node.instruments());
            for (const auto& [id, position]: _positions) {
                result.positions.push_back(position);
            }
            for (std::size_t i = 0; i < _venues.size(); ++i) {
                const SimulatedExchange* venue = _venues[i];
                VenueResult kept{.venue = std::string(venue->venue_name()),
                                 .balances = venue->account().balances(),
                                 .max_drawdowns = {},
                                 .funding = venue->account().funding(),
                                 .equity = i < _equity.size() ? _equity[i] : std::vector<EquityPoint>{},
                                 .stats = venue->stats()};
                for (const auto& [currency, balance]: kept.balances) {
                    if (const auto drawdown = venue->account().max_drawdown(currency)) {
                        kept.max_drawdowns.emplace(currency, *drawdown);
                    }
                }
                result.venues.push_back(std::move(kept));
            }
            result.execution = _node.execution().stats();
            if (const RiskEngine* risk = _node.risk()) {
                result.risk = risk->stats();
            }
        }

        // The clock before the node, whose engines keep time by it.
        BacktestConfig _config;
        ManualClock _clock;
        Node<Ts...> _node;
        BacktestDataClient<Ts...>* _history = nullptr; // the data engine's
        std::vector<SimulatedExchange*> _venues;       // the execution engine's
        std::vector<std::unique_ptr<DataSource<Ts...>>> _sources;
        std::vector<OrderFilled> _fills;
        std::vector<std::vector<EquityPoint>> _equity; // each venue's curve, as _venues
        std::size_t _fills_valued = 0;                 // fills there were when the accounts were last valued
        std::uint64_t _funding_valued = 0;             // likewise funding charged
        std::chrono::milliseconds _next_sample{};
        std::map<std::string, Position> _positions; // by instrument id
        ExecutionEngine::Listening _listening;
    };
}
