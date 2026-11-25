#pragma once

#include <algorithm>
#include <cassert>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include "engine/data/DataClient.h"
#include "engine/data/DataEngine.h"
#include "engine/data/DataEngineConfig.h"
#include "engine/data/InternalBars.h"
#include "engine/execution/ExecutionEngine.h"
#include "engine/node/NodeConfig.h"
#include "engine/node/NodeStage.h"
#include "engine/risk/RiskConfig.h"
#include "engine/risk/RiskEngine.h"
#include "engine/strategy/Strategy.h"
#include "engine/strategy/StrategyContext.h"
#include "engine/time/Clock.h"
#include "model/DataTraits.h"
#include "model/bar/Bar.h"
#include "model/domain/Currencies.h"
#include "model/domain/InstrumentId.h"
#include "model/domain/Price.h"
#include "model/instrument/Instruments.h"
#include "model/tick/QuoteTick.h"
#include "model/tick/TradeTick.h"
#include "tools/TypePack.h"

namespace scoof {
    // The engines and the strategies on them, wired the one way they are whatever runs them:
    // the bus, the data engine, the execution engine, the risk engine if configured, the
    // registries of instruments and currencies, and the strategies, made with context(); with
    // bars among `Ts`, InternalBars too, which builds a strategy's bars from the ticks. What
    // runs it gives the clock, has the venues add their clients (Venue::attach()), and takes
    // each step of starting when it is due: live, on an event loop, as the clients get ready
    // (live::LiveNode); in a backtest, as the data replayed reaches the start (sim::Backtest).
    // Being the same in both, a strategy finds the same engines in a backtest as live.
    //
    // It starts in three steps, in order, each only once the clients of the one before are
    // ready:
    //
    // 1. The data engine, and so the data clients, which load the instruments.
    // 2. The execution engine, and so the execution clients, which need the instruments to make
    //    sense of the account: to sync it, and to track its orders.
    // 3. The strategies: a strategy can neither subscribe to nor trade an instrument not
    //    loaded, and must not trade before the venues listen to what becomes of its orders.
    //
    // A client is ready as its `ready` says, by default its own ready() if it has one, else its
    // feed's: a market feed's ready(), its instruments loaded, a private feed's connected(),
    // logged in. One with none of these is ready at once, as a simulated venue's is.
    //
    // Readiness matters until the strategies start, not after: a feed that drops later
    // reconnects by itself.
    //
    // Single-threaded. `clock` must outlive it.
    template<MarketData... Ts>
    class Node final {
    public:
        using Engine = DataEngine<Ts...>;
        using Bus = typename Engine::Bus;
        using Context = StrategyContext<Ts...>;
        using Strategy = scoof::Strategy<Ts...>;
        using Ready = std::function<bool()>;

        // `instruments` are those known from the start; a venue's clients may load more.
        explicit Node(Clock& clock, NodeConfig config = {}, Instruments instruments = {}):
            _clock(clock),
            _config(std::move(config)),
            _instruments(std::move(instruments)),
            _data(_bus, _config.data),
            _execution(_instruments, _clock) {
            if constexpr (one_of<Bar, Ts...>) {
                // The first client of its id, so the engine takes it.
                [[maybe_unused]] const auto registered = _data.register_client(std::make_unique<InternalBars<Ts...>>(_data, _bus, _clock));
                assert(registered && "the engine refused the node's own first client");
            }
            _execution.set_reference_prices([this](const InstrumentId& instrument) { return reference_price(instrument); });
            if (_config.risk) {
                _risk.emplace(_execution, _instruments, _clock, *_config.risk, [this](const InstrumentId& instrument) { return reference_price(instrument); });
            }
        }

        Node(const Node&) = delete;
        Node& operator=(const Node&) = delete;

        // ---- Setting up ---------------------------------------------------------------------

        // What the venues' clients load the instruments into, and the engines and strategies
        // read them from.
        [[nodiscard]]
        Instruments& instruments() noexcept {
            return _instruments;
        }

        [[nodiscard]]
        const Instruments& instruments() const noexcept {
            return _instruments;
        }

        [[nodiscard]]
        Currencies& currencies() noexcept {
            return _currencies;
        }

        // Takes a venue's market data client; `ready` says when it can be traded on, by default
        // when its feed's ready(). Null, taking nothing, if the engine refuses it, as for a
        // second client of its id.
        template<typename Client>
            requires std::derived_from<Client, DataClient<Ts...>>
        Client* add_data_client(std::unique_ptr<Client> client, Ready ready = {}) {
            Client* added = client.get();
            if (!ready) {
                if constexpr (requires { added->feed().ready(); }) {
                    ready = [added] { return added->feed().ready(); };
                }
            }
            if (!_data.register_client(std::move(client))) {
                return nullptr;
            }
            if (ready) {
                _data_ready.push_back(std::move(ready));
            }
            return added;
        }

        // Takes a venue's execution client; `ready` says when it can trade, by default when its
        // ready(), else its feed's connected(). Null, taking nothing, if the engine refuses it.
        template<typename Client>
            requires std::derived_from<Client, ExecutionClient>
        Client* add_execution_client(std::unique_ptr<Client> client, Ready ready = {}) {
            Client* added = client.get();
            if (!ready) {
                if constexpr (requires { added->ready(); }) {
                    ready = [added] { return added->ready(); };
                } else if constexpr (requires { added->feed().connected(); }) {
                    ready = [added] { return added->feed().connected(); };
                }
            }
            if (!_execution.register_client(std::move(client))) {
                return nullptr;
            }
            if (ready) {
                _execution_ready.push_back(std::move(ready));
            }
            return added;
        }

        // Takes `strategy`, made with context(), to start with the others.
        Strategy& add_strategy(std::unique_ptr<Strategy> strategy) {
            return *_strategies.emplace_back(std::move(strategy));
        }

        // What a strategy of this node is made with.
        [[nodiscard]]
        Context context() noexcept {
            return Context{.data = _data, .bus = _bus, .execution = _execution, .instruments = _instruments, .clock = _clock};
        }

        // ---- Running ------------------------------------------------------------------------

        [[nodiscard]]
        NodeStage stage() const noexcept {
            return _stage;
        }

        // The first step. False, starting nothing, unless stopped, or if the engine refuses.
        [[nodiscard]]
        bool start_data() {
            if (_stage != NodeStage::Stopped || !_data.start()) {
                return false;
            }
            _stage = NodeStage::Data;
            return true;
        }

        // The second. False, starting nothing, unless the first is the last done and every data
        // client is ready, or if the engine refuses.
        [[nodiscard]]
        bool start_execution() {
            if (_stage != NodeStage::Data || !all_ready(_data_ready) || !_execution.start()) {
                return false;
            }
            _stage = NodeStage::Execution;
            return true;
        }

        // The third. False, starting nothing, unless the second is the last done and every
        // execution client is ready.
        [[nodiscard]]
        bool start_strategies() {
            if (_stage != NodeStage::Execution || !all_ready(_execution_ready)) {
                return false;
            }
            _stage = NodeStage::Strategies;
            for (const auto& strategy: _strategies) {
                strategy->start();
            }
            return true;
        }

        // Stops the strategies, whose on_stop() may cancel their orders, then the engines that
        // had started, however far it got. False if there was nothing to stop, or if an engine
        // would not stop.
        bool stop() {
            if (_stage == NodeStage::Stopped) {
                return false;
            }
            for (const auto& strategy: _strategies) {
                strategy->stop();
            }
            const bool execution = _stage < NodeStage::Execution || _execution.stop().has_value();
            const bool data = _data.stop().has_value();
            _stage = NodeStage::Stopped;
            return execution && data;
        }

        // While the strategies wait for the clients: how many of these are ready, the execution
        // clients counting from when they start.
        [[nodiscard]]
        std::size_t clients_ready() const {
            const auto ready = [](const Ready& check) { return check(); };
            const auto data = std::ranges::count_if(_data_ready, ready);
            const auto execution = _stage >= NodeStage::Execution ? std::ranges::count_if(_execution_ready, ready) : 0;
            return static_cast<std::size_t>(data + execution);
        }

        // Clients whose readiness the steps wait for.
        [[nodiscard]]
        std::size_t clients_awaited() const noexcept {
            return _data_ready.size() + _execution_ready.size();
        }

        // ---- What it runs on ----------------------------------------------------------------

        [[nodiscard]]
        Clock& clock() noexcept {
            return _clock;
        }

        [[nodiscard]]
        Engine& data() noexcept {
            return _data;
        }

        [[nodiscard]]
        Bus& bus() noexcept {
            return _bus;
        }

        [[nodiscard]]
        ExecutionEngine& execution() noexcept {
            return _execution;
        }

        // Null without a risk configuration.
        [[nodiscard]]
        RiskEngine* risk() noexcept {
            return _risk ? &*_risk : nullptr;
        }

    private:
        [[nodiscard]]
        static bool all_ready(const std::vector<Ready>& checks) {
            return std::ranges::all_of(checks, [](const Ready& check) { return check(); });
        }

        // What the risk engine values an order of `instrument` at, and the execution engine
        // seeds a pair's position from a balance at.
        [[nodiscard]]
        std::optional<Price> reference_price(const InstrumentId& instrument) const {
            if constexpr (one_of<QuoteTick, Ts...>) {
                // The mid, exact: one digit finer than the quote, so that half a tick is not lost.
                const QuoteTick* quote = _data.template last<QuoteTick>(instrument.value());
                if (const auto mid = quote ? quote->mid_price() : std::nullopt) {
                    return mid;
                }
            }
            if constexpr (one_of<TradeTick, Ts...>) {
                if (const TradeTick* trade = _data.template last<TradeTick>(instrument.value())) {
                    return trade->price();
                }
            }
            return std::nullopt;
        }

        // In the order they are made, and gone in reverse: the strategies before the engines
        // they hold on to, and the engines, with the clients, before the registries.
        Clock& _clock;
        NodeConfig _config;
        Instruments _instruments;
        Currencies _currencies;
        Bus _bus;
        Engine _data;
        ExecutionEngine _execution;
        std::optional<RiskEngine> _risk;
        std::vector<Ready> _data_ready;
        std::vector<Ready> _execution_ready;
        NodeStage _stage = NodeStage::Stopped;
        std::vector<std::unique_ptr<Strategy>> _strategies;
    };
}
