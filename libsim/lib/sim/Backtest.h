#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "DataTraits.h"
#include "QuoteTick.h"
#include "TradeTick.h"
#include "TypePack.h"
#include "bar/Bar.h"
#include "bus/MessageBus.h"
#include "data/DataEngine.h"
#include "data/DataEngineConfig.h"
#include "data/InternalBars.h"
#include "domain/InstrumentId.h"
#include "domain/Money.h"
#include "domain/Price.h"
#include "execution/ExecutionEngine.h"
#include "instrument/Instruments.h"
#include "node/Node.h"
#include "order/OrderEvent.h"
#include "order/OrderFilled.h"
#include "position/Position.h"
#include "risk/RiskConfig.h"
#include "risk/RiskEngine.h"
#include "sim/BacktestDataClient.h"
#include "sim/DataSource.h"
#include "sim/SimulatedExchange.h"
#include "strategy/Strategy.h"
#include "strategy/StrategyContext.h"
#include "time/ManualClock.h"

namespace scoof::sim {
    struct BacktestConfig final {
        // When the strategies start: the data before it only warms up the venues and the
        // history requests are answered from. At the first item's time if not given.
        std::optional<std::chrono::milliseconds> start{};
        // Data after it is not replayed; the clock runs on to it, firing the timers due.
        std::optional<std::chrono::milliseconds> end{};
        // The risk engine's, if there is to be one. It values orders at the last quote's mid,
        // else the last trade's price.
        std::optional<RiskConfig> risk{};
        DataEngineConfig data{};
    };

    // What one venue's account came to.
    struct VenueResult final {
        std::string venue;
        std::map<std::string, Money<>, std::less<>> balances;      // at the end, per currency
        std::map<std::string, Money<>, std::less<>> max_drawdowns; // per currency
        SimulatedExchangeStats stats;
    };

    struct BacktestResult final {
        std::uint64_t items = 0;           // replayed
        std::chrono::milliseconds start{}; // when the strategies started
        std::chrono::milliseconds end{};   // the clock's time when they stopped
        std::vector<OrderFilled> fills;    // every fill, in order
        std::vector<Position> positions;   // as each instrument's was left, by instrument id
        std::vector<VenueResult> venues;   // in the order added
        ExecutionStats execution{};
        std::optional<RiskStats> risk{};
    };

    // Runs strategies over past market data, as they would have run live: the same strategies,
    // on the same Node of engines as live::LiveNode runs, but on a ManualClock that the data
    // moves, and with SimulatedExchanges for venues.
    //
    // Set it up with the venues, by add_venue() or as SimVenues attached to node(), the data and
    // the strategies, made with context(), then run() it, once. For each item, in time order (that of the source added first, of items of one
    // time), run() moves the clock to its time, firing the timers due, gives it to the venues,
    // which work their orders against it, and then publishes it through the data engine to the
    // strategies. So what a strategy does on seeing an item trades against the market as the
    // item left it, never before; and an order resting on the venue trades on what comes next.
    //
    // The data engine's clients are a BacktestDataClient, the default, which answers history
    // requests from the data replayed so far, and, with bars among Ts, InternalBars, which builds
    // bars from the ticks.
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
            auto history = std::make_unique<BacktestDataClient<Ts...>>();
            _history = history.get();
            static_cast<void>(_node.data().register_client(std::move(history)));
            static_cast<void>(_node.data().set_default_client(BacktestDataClient<Ts...>::ID));
            if constexpr (one_of<Bar, Ts...>) {
                static_cast<void>(_node.data().register_client(std::make_unique<InternalBars<Ts...>>(_node.data(), _node.bus(), _clock)));
            }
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
                result.start = _clock.now();
                started = true;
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
                const Data item = std::move(*heads[pick]);
                heads[pick] = _sources[pick]->next();
                const auto at = time_of(item);
                if (_config.end && at > *_config.end) {
                    break; // the earliest left: all the rest are later
                }
                if (!started && (!_config.start || at >= *_config.start)) {
                    start_strategies(_config.start.value_or(at));
                }
                replay(item, started);
                ++result.items;
            }
            if (!started) {
                start_strategies(_config.start.value_or(_clock.now()));
            }
            if (_config.end) {
                _clock.advance_to(*_config.end);
            }

            static_cast<void>(_node.stop());
            result.end = _clock.now();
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
        void replay(const Data& item, const bool publish) {
            _clock.advance_to(time_of(item));
            std::visit([&](const auto& typed) {
                using T = std::decay_t<decltype(typed)>;
                if constexpr (std::is_same_v<T, QuoteTick> || std::is_same_v<T, TradeTick>) {
                    for (SimulatedExchange* venue: _venues) {
                        venue->process(typed);
                    }
                }
            }, item);
            _history->record(item);
            if (publish) {
                static_cast<void>(_node.data().process(item));
            }
        }

        void collect(BacktestResult& result) {
            result.fills = _fills;
            for (const auto& [id, position]: _positions) {
                result.positions.push_back(position);
            }
            for (const SimulatedExchange* venue: _venues) {
                VenueResult kept{.venue = std::string(venue->venue_name()), .balances = venue->account().balances(), .max_drawdowns = {}, .stats = venue->stats()};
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
        std::map<std::string, Position> _positions; // by instrument id
        ExecutionEngine::Listening _listening;
    };
}
