#pragma once

#include <algorithm>
#include <chrono>
#include <concepts>
#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include "DataTraits.h"
#include "QuoteTick.h"
#include "TradeTick.h"
#include "TypePack.h"
#include "common/LoopClock.h"
#include "data/ComponentState.h"
#include "data/DataClient.h"
#include "data/DataEngine.h"
#include "data/DataEngineConfig.h"
#include "domain/Currencies.h"
#include "domain/InstrumentId.h"
#include "domain/Price.h"
#include "execution/ExecutionEngine.h"
#include "instrument/Instruments.h"
#include "io/IOContext.h"
#include "io/Timer.h"
#include "risk/RiskConfig.h"
#include "risk/RiskEngine.h"
#include "strategy/Strategy.h"
#include "strategy/StrategyContext.h"

namespace scoof::adapter {
    struct LiveNodeConfig final {
        // The risk engine's, if there is to be one: for live trading, there should. It values
        // orders at the last quote's mid, else the last trade's price, so subscribe to one of
        // them for each instrument traded.
        std::optional<RiskConfig> risk{};
        DataEngineConfig data{};
        // How often it looks, after start(), whether the clients are ready.
        std::chrono::milliseconds ready_poll = std::chrono::milliseconds(100);
    };

    // Runs strategies live: the engines, the venues' clients and the strategies on one event
    // loop, with the system's time. The live counterpart of sim::Backtest, so the same strategy
    // classes run in both, made with context().
    //
    // Set it up with the venues' clients, made on instruments() and currencies(), which they
    // load the instruments into, and the strategies; then start() it, and run the loop. It
    // starts in three steps, each once the one before is ready:
    //
    // 1. The data engine, and so the data clients, which load the instruments.
    // 2. The execution engine, and so the execution clients, which need the instruments to make
    //    sense of the account: to sync it, as Bybit's does, and to track its orders.
    // 3. The strategies: a strategy can neither subscribe to nor trade an instrument not
    //    loaded, and must not trade before the venue's private feed listens, or it would miss
    //    what becomes of its orders.
    //
    // A client is ready as its `ready` says, by default its own ready() if it has one, as a
    // RestExecutionClient has, else its feed's: a market feed's ready(), its instruments
    // loaded, a private feed's connected(), logged in.
    //
    // Readiness is checked until the strategies start, not after: a feed that drops later
    // reconnects by itself, and an order sent meanwhile is still placed, its events coming
    // once the private feed is back.
    //
    // Single-threaded: use it on the loop's thread. `context` must outlive it.
    template<MarketData... Ts>
    class LiveNode final {
    public:
        using Engine = DataEngine<Ts...>;
        using Bus = typename Engine::Bus;
        using Context = StrategyContext<Ts...>;
        using Strategy = scoof::Strategy<Ts...>;
        using Ready = std::function<bool()>;

        explicit LiveNode(const io::IOContext& context, LiveNodeConfig config = {}):
            _context(context),
            _config(std::move(config)),
            _clock(context),
            _data(_bus, _config.data),
            _execution(_instruments, _clock) {
            if (_config.risk) {
                _risk.emplace(_execution, _instruments, _clock, *_config.risk, [this](const InstrumentId& instrument) { return reference_price(instrument); });
            }
        }

        LiveNode(const LiveNode&) = delete;
        LiveNode& operator=(const LiveNode&) = delete;

        // ---- Setting up ---------------------------------------------------------------------

        // What the venues' clients load the instruments into, and the engines and strategies
        // read them from.
        [[nodiscard]]
        Instruments& instruments() noexcept {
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

        // Starts the data engine, and so its clients; the execution engine, and so its clients,
        // once those are ready; and the strategies once these are, then calls `on_ready`; all as
        // the loop runs. False, starting nothing, if started already, or if the data engine
        // would not start.
        [[nodiscard]]
        bool start(std::function<void()> on_ready = {}) {
            if (_started || !_data.start()) {
                return false;
            }
            _started = true;
            _on_ready = std::move(on_ready);
            _waiting = _context.after(std::chrono::milliseconds(0), [this] { check_ready(); });
            return true;
        }

        // Stops the strategies, whose on_stop() may cancel their orders, then the engines. The
        // requests the strategies made go out only as the loop runs on: run it a little longer
        // before leaving it. False, stopping nothing, unless started.
        bool stop() {
            if (!_started) {
                return false;
            }
            _started = false;
            _waiting.cancel();
            for (const auto& strategy: _strategies) {
                strategy->stop();
            }
            _running = false;
            // The execution engine is not running if the data clients never got ready.
            const bool execution = _execution.state() != ComponentState::Running || _execution.stop().has_value();
            const bool data = _data.stop().has_value();
            return execution && data;
        }

        // The strategies have started: every client was ready.
        [[nodiscard]]
        bool running() const noexcept {
            return _running;
        }

        // While the strategies wait for the clients: how many of these are ready, the execution
        // clients counting from when they start.
        [[nodiscard]]
        std::size_t clients_ready() const {
            const auto ready = [](const Ready& check) { return check(); };
            const auto data = std::ranges::count_if(_data_ready, ready);
            const auto execution = _execution.state() == ComponentState::Running ? std::ranges::count_if(_execution_ready, ready) : 0;
            return static_cast<std::size_t>(data + execution);
        }

        [[nodiscard]]
        std::size_t clients_awaited() const noexcept {
            return _data_ready.size() + _execution_ready.size();
        }

        // ---- What it runs on ----------------------------------------------------------------

        [[nodiscard]]
        LoopClock& clock() noexcept {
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
        void check_ready() {
            const auto ready = [](const Ready& check) { return check(); };
            if (!std::ranges::all_of(_data_ready, ready)) {
                return wait();
            }
            // It refuses only to start again while running, which it is not.
            if (_execution.state() != ComponentState::Running && !_execution.start()) {
                return wait();
            }
            if (!std::ranges::all_of(_execution_ready, ready)) {
                return wait();
            }
            _running = true;
            for (const auto& strategy: _strategies) {
                strategy->start();
            }
            if (_on_ready) {
                _on_ready();
            }
        }

        void wait() {
            _waiting = _context.after(_config.ready_poll, [this] { check_ready(); });
        }

        [[nodiscard]]
        std::optional<Price<>> reference_price(const InstrumentId& instrument) const {
            if constexpr (one_of<QuoteTick, Ts...>) {
                if (const QuoteTick* quote = _data.template last<QuoteTick>(instrument.value())) {
                    return (quote->bid() + quote->ask()) / 2;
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
        const io::IOContext& _context;
        LiveNodeConfig _config;
        Instruments _instruments;
        Currencies _currencies;
        LoopClock _clock;
        Bus _bus;
        Engine _data;
        ExecutionEngine _execution;
        std::optional<RiskEngine> _risk;
        std::vector<Ready> _data_ready;
        std::vector<Ready> _execution_ready;
        std::function<void()> _on_ready;
        io::Timer _waiting;
        bool _started = false;
        bool _running = false;
        std::vector<std::unique_ptr<Strategy>> _strategies;
    };
}
