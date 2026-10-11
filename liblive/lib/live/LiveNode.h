#pragma once

#include <chrono>
#include <concepts>
#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <utility>

#include "DataTraits.h"
#include "data/DataClient.h"
#include "data/DataEngine.h"
#include "data/DataEngineConfig.h"
#include "domain/Currencies.h"
#include "execution/ExecutionEngine.h"
#include "instrument/Instruments.h"
#include "io/IOContext.h"
#include "io/Timer.h"
#include "live/LoopClock.h"
#include "node/Node.h"
#include "risk/RiskConfig.h"
#include "risk/RiskEngine.h"
#include "strategy/Strategy.h"
#include "strategy/StrategyContext.h"

namespace scoof::live {
    struct LiveNodeConfig final {
        // The risk engine's, if there is to be one: for live trading, there should. It values
        // orders at the last quote's mid, else the last trade's price, so subscribe to one of
        // them for each instrument traded.
        std::optional<RiskConfig> risk{};
        DataEngineConfig data{};
        // How often it looks, after start(), whether the clients are ready.
        std::chrono::milliseconds ready_poll = std::chrono::milliseconds(100);
    };

    // Runs strategies live: a Node, of the engines and the strategies, with the venues' clients
    // on one event loop, with the system's time. The live counterpart of sim::Backtest, which
    // runs the same Node, so the same strategy classes run in both, made with context().
    //
    // Set it up with the venues, attached to node(), whose clients load the instruments into
    // instruments() and currencies(), and the strategies; then start() it, and run the loop. It
    // takes the node's three steps of starting as the loop runs, each once the clients of the
    // one before are ready, as the Node says: the data clients, then the execution clients, as
    // Bybit's syncs the account and a RestExecutionClient waits for its private feed, then the
    // strategies, which would miss what becomes of their orders before that.
    //
    // Readiness is checked until the strategies start, not after: a feed that drops later
    // reconnects by itself, and an order sent meanwhile is still placed, its events coming
    // once the private feed is back.
    //
    // Single-threaded: use it on the loop's thread. `context` must outlive it.
    template<MarketData... Ts>
    class LiveNode final {
    public:
        using Node = scoof::Node<Ts...>;
        using Engine = DataEngine<Ts...>;
        using Bus = typename Engine::Bus;
        using Context = StrategyContext<Ts...>;
        using Strategy = scoof::Strategy<Ts...>;
        using Ready = typename Node::Ready;

        explicit LiveNode(const io::IOContext& context, LiveNodeConfig config = {}):
            _context(context),
            _config(std::move(config)),
            _clock(context),
            _node(_clock, {.risk = _config.risk, .data = _config.data}) {}

        LiveNode(const LiveNode&) = delete;
        LiveNode& operator=(const LiveNode&) = delete;

        // ---- Setting up ---------------------------------------------------------------------

        // The engines and the strategies it runs: what a Venue attaches to.
        [[nodiscard]]
        Node& node() noexcept {
            return _node;
        }

        // What the venues' clients load the instruments into, and the engines and strategies
        // read them from.
        [[nodiscard]]
        Instruments& instruments() noexcept {
            return _node.instruments();
        }

        [[nodiscard]]
        Currencies& currencies() noexcept {
            return _node.currencies();
        }

        // Takes a client as the node does; see Node::add_data_client().
        template<typename Client>
            requires std::derived_from<Client, DataClient<Ts...>>
        Client* add_data_client(std::unique_ptr<Client> client, Ready ready = {}) {
            return _node.add_data_client(std::move(client), std::move(ready));
        }

        // Takes a client as the node does; see Node::add_execution_client().
        template<typename Client>
            requires std::derived_from<Client, ExecutionClient>
        Client* add_execution_client(std::unique_ptr<Client> client, Ready ready = {}) {
            return _node.add_execution_client(std::move(client), std::move(ready));
        }

        // Takes `strategy`, made with context(), to start with the others.
        Strategy& add_strategy(std::unique_ptr<Strategy> strategy) {
            return _node.add_strategy(std::move(strategy));
        }

        // What a strategy of this node is made with.
        [[nodiscard]]
        Context context() noexcept {
            return _node.context();
        }

        // ---- Running ------------------------------------------------------------------------

        // Starts the data engine, and so its clients; the execution engine, and so its clients,
        // once those are ready; and the strategies once these are, then calls `on_ready`; all as
        // the loop runs. False, starting nothing, if started already, or if the data engine
        // would not start.
        [[nodiscard]]
        bool start(std::function<void()> on_ready = {}) {
            if (!_node.start_data()) {
                return false;
            }
            _on_ready = std::move(on_ready);
            _waiting = _context.after(std::chrono::milliseconds(0), [this] { check_ready(); });
            return true;
        }

        // Stops the strategies, whose on_stop() may cancel their orders, then the engines. The
        // requests the strategies made go out only as the loop runs on: run it a little longer
        // before leaving it. False, stopping nothing, unless started.
        bool stop() {
            _waiting.cancel();
            return _node.stop();
        }

        // The strategies have started: every client was ready.
        [[nodiscard]]
        bool running() const noexcept {
            return _node.stage() == NodeStage::Strategies;
        }

        // While the strategies wait for the clients: how many of these are ready, the execution
        // clients counting from when they start.
        [[nodiscard]]
        std::size_t clients_ready() const {
            return _node.clients_ready();
        }

        [[nodiscard]]
        std::size_t clients_awaited() const noexcept {
            return _node.clients_awaited();
        }

        // ---- What it runs on ----------------------------------------------------------------

        [[nodiscard]]
        LoopClock& clock() noexcept {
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

    private:
        // Takes the steps that are due, and looks again later unless the strategies started:
        // each step refuses while the clients before it are not ready.
        void check_ready() {
            if (_node.stage() == NodeStage::Data && !_node.start_execution()) {
                return wait();
            }
            if (!_node.start_strategies()) {
                return wait();
            }
            if (_on_ready) {
                _on_ready();
            }
        }

        void wait() {
            _waiting = _context.after(_config.ready_poll, [this] { check_ready(); });
        }

        // The clock before the node, whose engines keep time by it.
        const io::IOContext& _context;
        LiveNodeConfig _config;
        LoopClock _clock;
        Node _node;
        std::function<void()> _on_ready;
        io::Timer _waiting;
    };
}
