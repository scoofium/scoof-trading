// A trading robot on Bybit: a LiveNode running one strategy on a linear perpetual, with
// Bybit's market data and its orders placed through a BybitExecutionClient. Its strategy holds a
// position of --qty, long while a fast EMA of the bars' closes is above a slow one and short
// while below, switching with a market order at each crossover; it starts once its averages
// are warm, from the latest bars. It is an example of the plumbing, not a strategy to trade.
//
// Demo trading by default: paper trading on Bybit's real market. Mainnet, real money, only
// with --confirm-mainnet. On Ctrl+C or SIGTERM, or after --seconds, it cancels its orders,
// closes its position, and gives those requests a few seconds to go out before it ends.
//
// On each login the execution client syncs the account: the position it starts from, and the
// open orders. Orders it did not place, such as those left by a run before, are told of; with
// --cancel-foreign-orders they are canceled, for an account the robot alone trades.
//
// The API key is read from the environment, never the command line, which other users see:
//   BYBIT_API_KEY, BYBIT_API_SECRET   of the environment traded on: a demo key for demo
//
// Usage: bybit_robot [--env demo|testnet|mainnet] [--confirm-mainnet] [--cancel-foreign-orders]
//                    [--symbol SYMBOL] [--qty QTY] [--fast N] [--slow N] [--bars SPEC] [--seconds N]
//   defaults: --env demo --symbol BTCUSDT --qty 0.001 --fast 9 --slow 21 --bars 1-MINUTE

#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstdlib>
#include <format>
#include <memory>
#include <optional>
#include <print>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

#include "QuoteTick.h"
#include "TradeTick.h"
#include "bar/Bar.h"
#include "bybit/BybitDataClient.h"
#include "bybit/BybitExecutionClient.h"
#include "bybit/Environment.h"
#include "bybit/Symbology.h"
#include "common/DecimalText.h"
#include "common/LiveNode.h"
#include "common/RestFetch.h"
#include "https/HttpsClient.h"
#include "indicator/Averages.h"
#include "indicator/Inputs.h"
#include "io/IOContext.h"
#include "io/Timer.h"

namespace {
    namespace adapter = scoof::adapter;
    namespace bybit = scoof::adapter::bybit;
    namespace api = scoof::bybit;
    using scoof::Bar;
    using scoof::QuoteTick;
    using scoof::TradeTick;
    using Node = adapter::LiveNode<QuoteTick, TradeTick, Bar>;
    using namespace std::chrono_literals;

    // How long requests made on stopping have to go out.
    constexpr auto SHUTDOWN_GRACE = 3s;

    struct Options final {
        bybit::Environment environment = bybit::Environment::demo;
        bool confirm_mainnet = false;
        bool cancel_foreign_orders = false;
        std::string symbol = "BTCUSDT";
        std::string qty = "0.001";
        std::size_t fast = 9;
        std::size_t slow = 21;
        std::string bars = "1-MINUTE";
        std::chrono::seconds duration{0}; // until stopped
    };

    std::string_view name(const bybit::Environment environment) {
        switch (environment) {
            case bybit::Environment::mainnet:
                return "mainnet";
            case bybit::Environment::testnet:
                return "testnet";
            case bybit::Environment::demo:
                return "demo";
        }
        return "?";
    }

    std::string timestamp(const std::chrono::milliseconds time) {
        return std::format("{:%F %T}", std::chrono::floor<std::chrono::seconds>(std::chrono::sys_time<std::chrono::milliseconds>(time)));
    }

    // Long `qty` while the fast average is above the slow one, short while below.
    class EmaCross final: public Node::Strategy {
    public:
        EmaCross(const Node::Context context, const scoof::InstrumentId instrument, const scoof::Quantity<> qty, const std::string_view bars, const std::size_t fast,
                 const std::size_t slow):
            Strategy("emacross", context),
            _instrument(instrument),
            _wanted_qty(qty),
            _bar_type(std::format("{}-{}-LAST-EXTERNAL", instrument.value(), bars)),
            _fast_period(fast),
            _slow_period(slow) {}

    protected:
        void on_start() override {
            const scoof::Instrument* instrument = context().instruments.find(_instrument);
            const auto qty = instrument ? scoof::spec_of(*instrument).make_quantity(_wanted_qty) : std::nullopt;
            if (!qty || qty->raw() == 0) {
                std::println(stderr, "{}: not loaded, or {} does not fit its size step; not trading", _instrument.value(), _wanted_qty);
                return;
            }
            _qty = *qty;

            // Quotes for the risk engine to value the orders by, and the bars.
            if (!subscribe<QuoteTick>(_instrument.value()) || !subscribe<Bar>(_bar_type)) {
                std::println(stderr, "could not subscribe to {}", _bar_type);
                return;
            }
            _fast = bind<Bar>(_bar_type, scoof::indicator::Ema(_fast_period), scoof::indicator::input::close);
            _slow = bind<Bar>(_bar_type, scoof::indicator::Ema(_slow_period), scoof::indicator::input::close);
            const bool asked = request<Bar>(_bar_type, {.limit = 3 * _slow_period}, [this](const std::span<const Bar> history) {
                for (const Bar& bar: history) {
                    _fast->update(scoof::indicator::input::close(bar));
                    _slow->update(scoof::indicator::input::close(bar));
                }
                std::println("warmed up from {} bars: fast {:.2f}, slow {:.2f}", history.size(), _fast->value(), _slow->value());
            });
            if (!asked) {
                std::println(stderr, "could not ask for the history of {}; warming up from live bars", _bar_type);
            }
            std::println("trading {} of {} on {} bars, EMA {} against {}", _qty, _instrument.value(), _bar_type, _fast_period, _slow_period);
        }

        void on_stop() override {
            const std::size_t canceled = cancel_all(_instrument);
            const scoof::Position* held = position(_instrument);
            if (held == nullptr || held->side() == scoof::PositionSide::Flat) {
                std::println("stopping: {} orders canceled, flat", canceled);
                return;
            }
            const auto side = held->side() == scoof::PositionSide::Long ? scoof::OrderSide::Sell : scoof::OrderSide::Buy;
            std::println("stopping: {} orders canceled, closing {} {}", canceled, held->side() == scoof::PositionSide::Long ? "long" : "short", held->quantity());
            report(market(_instrument, side, held->quantity(), true));
        }

        void on_bar(const Bar& bar) override {
            if (_fast == nullptr || !_fast->ready() || !_slow->ready()) {
                return;
            }
            const bool above = _fast->value() > _slow->value();
            std::println("{} close {}  fast {:.2f}  slow {:.2f}", timestamp(bar.ts_event()), bar.close(), _fast->value(), _slow->value());
            const bool crossed = _above.has_value() && *_above != above;
            const bool first = !_above.has_value();
            _above = above;
            if (crossed || first) {
                hold(above ? 1 : -1);
            }
        }

        void on_order_event(const scoof::Order& order, const scoof::OrderEvent& event) override {
            std::visit([&]<typename E>(const E& concrete) {
                if constexpr (std::is_same_v<E, scoof::OrderFilled>) {
                    std::println("  order {} filled {} at {}", order.client_order_id().value(), concrete.last_quantity, concrete.last_price);
                } else if constexpr (std::is_same_v<E, scoof::OrderRejected>) {
                    std::println("  order {} rejected: {}", order.client_order_id().value(), concrete.reason);
                } else if constexpr (std::is_same_v<E, scoof::OrderAccepted>) {
                    std::println("  order {} accepted as {}", order.client_order_id().value(), concrete.venue_order_id.value());
                }
            }, event);
        }

        void on_position(const scoof::Position& position) override {
            const auto side = position.side() == scoof::PositionSide::Long ? "long" : position.side() == scoof::PositionSide::Short ? "short" : "flat";
            std::println("  position {} {} {}", position.instrument_id().value(), side, position.quantity());
        }

    private:
        // Trades to a position of `direction` times the quantity: 1 long, -1 short. Not while an
        // order of its own is open, as it would trade on top of it.
        void hold(const int direction) {
            if (!open_orders().empty()) {
                std::println("  an order is still open; holding");
                return;
            }
            const scoof::Position* held = position(_instrument);
            std::int64_t current = 0; // in raw units of the size step
            if (held != nullptr && held->side() != scoof::PositionSide::Flat) {
                const auto at_step = scoof::spec_of(*context().instruments.find(_instrument)).make_quantity(held->quantity());
                if (!at_step) {
                    std::println(stderr, "  the position {} does not fit the size step; not trading", held->quantity());
                    return;
                }
                current = static_cast<std::int64_t>(at_step->raw()) * (held->side() == scoof::PositionSide::Long ? 1 : -1);
            }
            const std::int64_t delta = direction * static_cast<std::int64_t>(_qty.raw()) - current;
            if (delta == 0) {
                return;
            }
            const auto side = delta > 0 ? scoof::OrderSide::Buy : scoof::OrderSide::Sell;
            const scoof::Quantity<> size(static_cast<scoof::FixedValue>(delta > 0 ? delta : -delta), _qty.precision());
            std::println("  {} {} to go {}", side == scoof::OrderSide::Buy ? "buying" : "selling", size, direction > 0 ? "long" : "short");
            report(market(_instrument, side, size));
        }

        static void report(const OrderResult& result) {
            if (!result) {
                std::println(stderr, "  the order was not submitted: execution engine error {}", static_cast<int>(result.error()));
            }
        }

        scoof::InstrumentId _instrument;
        scoof::Quantity<> _wanted_qty;
        scoof::Quantity<> _qty{0, 0};
        std::string _bar_type;
        std::size_t _fast_period;
        std::size_t _slow_period;
        scoof::indicator::Ema* _fast = nullptr;
        scoof::indicator::Ema* _slow = nullptr;
        std::optional<bool> _above; // where the fast average was, at the last bar
    };

    std::optional<Options> parse(const int argc, char** argv) {
        Options options;
        for (int i = 1; i < argc; ++i) {
            const std::string_view arg = argv[i];
            const bool has_value = i + 1 < argc;
            if (arg == "--env" && has_value) {
                const std::string_view env = argv[++i];
                if (env == "demo") {
                    options.environment = bybit::Environment::demo;
                } else if (env == "testnet") {
                    options.environment = bybit::Environment::testnet;
                } else if (env == "mainnet") {
                    options.environment = bybit::Environment::mainnet;
                } else {
                    return std::nullopt;
                }
            } else if (arg == "--confirm-mainnet") {
                options.confirm_mainnet = true;
            } else if (arg == "--cancel-foreign-orders") {
                options.cancel_foreign_orders = true;
            } else if (arg == "--symbol" && has_value) {
                options.symbol = argv[++i];
            } else if (arg == "--qty" && has_value) {
                options.qty = argv[++i];
            } else if (arg == "--fast" && has_value) {
                options.fast = std::stoul(argv[++i]);
            } else if (arg == "--slow" && has_value) {
                options.slow = std::stoul(argv[++i]);
            } else if (arg == "--bars" && has_value) {
                options.bars = argv[++i];
            } else if (arg == "--seconds" && has_value) {
                options.duration = std::chrono::seconds(std::stol(argv[++i]));
            } else {
                return std::nullopt;
            }
        }
        return options;
    }

    std::optional<std::string> from_environment(const char* variable) {
        const char* value = std::getenv(variable);
        return value != nullptr && *value != '\0' ? std::optional(std::string(value)) : std::nullopt;
    }
}

int main(const int argc, char** argv) {
    const auto options = parse(argc, argv);
    if (!options || options->fast == 0 || options->slow <= options->fast) {
        std::println(stderr, "usage: bybit_robot [--env demo|testnet|mainnet] [--confirm-mainnet] [--cancel-foreign-orders] [--symbol SYMBOL] [--qty QTY] "
                             "[--fast N] [--slow N] [--bars SPEC] [--seconds N]\n       (the slow period must be longer than the fast one)");
        return 2;
    }
    if (options->environment == bybit::Environment::mainnet && !options->confirm_mainnet) {
        std::println(stderr, "error: mainnet trades real money; add --confirm-mainnet if that is meant");
        return 2;
    }
    const auto key = from_environment("BYBIT_API_KEY");
    const auto secret = from_environment("BYBIT_API_SECRET");
    if (!key || !secret) {
        std::println(stderr, "error: set BYBIT_API_KEY and BYBIT_API_SECRET to a {} API key", name(options->environment));
        return 2;
    }
    const auto instrument = bybit::instrument_id(api::Category::Linear, options->symbol);
    const auto qty_decimal = scoof::protocol::parse_decimal(options->qty);
    if (!instrument || !qty_decimal || qty_decimal->raw() <= 0) {
        std::println(stderr, "error: {} is no symbol, or {} no quantity", options->symbol, options->qty);
        return 2;
    }
    const scoof::Quantity<> qty(static_cast<scoof::FixedValue>(qty_decimal->raw()), qty_decimal->precision());

    const scoof::io::IOContext context;
    // Market data from where the environment's market is: mainnet's for demo trading.
    auto market_http = scoof::https::HttpsClient::create(context, {.host = std::string(bybit::market_rest_host(options->environment))});
    auto trading_http = scoof::https::HttpsClient::create(context, {.host = std::string(bybit::rest_host(options->environment))});
    if (!market_http || !trading_http) {
        std::println(stderr, "error: {}", (market_http ? trading_http.error() : market_http.error()).message());
        return 1;
    }

    // Held to the strategy's size: an order flips the position at most, and a few a minute.
    scoof::RiskConfig risk{
        .limits = {.max_order_quantity = scoof::Quantity<>(2 * qty.raw(), qty.precision()), .max_position_quantity = qty, .max_open_orders = 2},
        .submit_rate = scoof::RateLimit{.count = 10, .interval = 1min},
    };
    Node node(context, {.risk = std::move(risk)});

    // Stops the strategy, which closes its position, then lets its requests go out and ends.
    bool stopping = false;
    scoof::io::Timer grace;
    const auto shutdown = [&] {
        if (stopping) {
            return;
        }
        stopping = true;
        std::println("shutting down");
        if (!node.stop()) {
            std::println(stderr, "the node had not started");
        }
        grace = context.after(SHUTDOWN_GRACE, [&] { context.stop(); });
    };

    auto* data = node.add_data_client(std::make_unique<bybit::BybitDataClient<QuoteTick, TradeTick, Bar>>(
        context, adapter::fetch_with(*market_http), node.instruments(), node.currencies(),
        bybit::MarketFeedConfig{.categories = {api::Category::Linear}, .environment = options->environment}));

    bybit::ExecutionClientConfig trading;
    trading.feed.credentials = {.key = *key, .secret = *secret};
    trading.feed.environment = options->environment;
    trading.cancel_foreign_orders = options->cancel_foreign_orders;
    auto* execution = node.add_execution_client(std::make_unique<bybit::BybitExecutionClient>(
        context, adapter::send_with(*trading_http), node.instruments(), std::move(trading),
        bybit::ExecutionClientCallbacks{
            .feed = {
                .on_logged_in = [] { std::println("private stream: logged in"); },
                .on_login_failed = [&](const std::string_view reason) {
                    std::println(stderr, "private stream: login refused: {} (is the key one of {}'s?)", reason, name(options->environment));
                    shutdown();
                },
                .on_disconnected = [](const scoof::ws::WSCloseInfo&, const std::chrono::milliseconds retry_in) {
                    std::println(stderr, "private stream: disconnected; again in {}", retry_in);
                },
            },
            .on_request_failed = [](const adapter::OrderRequestFailure& failure) {
                std::println(stderr, "  {} {}: {}{}", failure.client_order_id.value(), adapter::to_string(failure.request), failure.reason,
                             failure.outcome_unknown ? " (outcome unknown: Bybit will be asked)" : "");
            },
            .on_synced = [&](const adapter::AccountSync& sync) {
                std::println("account synced: {} positions, {} open orders, {} not placed by this run{}", sync.positions, sync.open_orders, sync.foreign_orders,
                             sync.looked_up > 0 ? std::format(", {} closed meanwhile looked up", sync.looked_up) : "");
                if (sync.foreign_canceled > 0) {
                    std::println("  canceling the {} orders not placed by this run", sync.foreign_canceled);
                } else if (sync.foreign_orders > 0) {
                    std::println(stderr, "  warning: {} open orders were not placed by this run; the strategy does not see them, but their fills move "
                                         "its position (--cancel-foreign-orders cancels them)",
                                 sync.foreign_orders);
                }
            },
            .on_sync_failed = [](const std::string_view reason) { std::println(stderr, "account sync failed, trying again: {}", reason); },
        }));
    if (data == nullptr || execution == nullptr) {
        std::println(stderr, "error: the engines refused a client");
        return 1;
    }
    node.add_strategy(std::make_unique<EmaCross>(node.context(), *instrument, qty, options->bars, options->fast, options->slow));

    auto signals = context.on_signals({SIGINT, SIGTERM}, [&](int) { shutdown(); });
    if (!signals) {
        std::println(stderr, "error: {}", signals.error().message());
        return 1;
    }
    scoof::io::Timer deadline;
    if (options->duration.count() > 0) {
        deadline = context.after(options->duration, shutdown);
    }

    std::println("bybit_robot on {}, {} (Ctrl+C to stop)", name(options->environment), instrument->value());
    if (!node.start([&] { std::println("ready: instruments loaded, logged in, account synced; strategy started"); })) {
        std::println(stderr, "error: the engines would not start");
        return 1;
    }
    // Says what it waits for, until the strategy starts.
    scoof::io::Timer progress;
    std::function<void()> report_progress = [&] {
        if (node.running() || stopping) {
            return;
        }
        std::println("waiting: {} of {} clients ready", node.clients_ready(), node.clients_awaited());
        progress = context.after(5s, report_progress);
    };
    progress = context.after(5s, report_progress);

    context.run();

    const auto& stats = execution->stats();
    std::println("orders: {} sent, {} refused, {} with unknown outcome ({} look-ups), {} not sent; {} cancels", stats.submits, stats.refused, stats.unknown,
                 stats.look_ups, stats.invalid, stats.cancels);
    if (const scoof::RiskEngine* checks = node.risk()) {
        std::println("risk: {} denied", checks->stats().denied);
    }
    return 0;
}
