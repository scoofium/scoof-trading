#include "RobotRunner.h"

#include <chrono>
#include <csignal>
#include <cstdlib>
#include <array>
#include <format>
#include <functional>
#include <memory>
#include <optional>
#include <print>
#include <string>
#include <utility>

#include "common/DecimalText.h"
#include "io/Timer.h"
#include "risk/RiskConfig.h"
#include "strategy/EmaCross.h"

namespace scoof::robot {
    namespace {
        using namespace std::chrono_literals;

        // How long requests made on stopping have to go out.
        constexpr auto SHUTDOWN_GRACE = 3s;
        // How often it says what it waits for, until the strategy starts.
        constexpr auto PROGRESS_INTERVAL = 5s;

        std::optional<std::string> from_environment(const std::string_view variable) {
            const char* value = std::getenv(std::string(variable).c_str());
            return value != nullptr && *value != '\0' ? std::optional(std::string(value)) : std::nullopt;
        }

        // The API key the venue's variables hold, or why there is none.
        std::expected<VenueCredentials, std::string> credentials_of(const RobotVenue& venue, const Environment environment) {
            const VenueKeyVariables variables = venue.venue->key_variables();
            const auto key = from_environment(variables.key);
            const auto secret = from_environment(variables.secret);
            const auto passphrase = variables.passphrase.empty() ? std::optional<std::string>("") : from_environment(variables.passphrase);
            if (!key || !secret || !passphrase) {
                const std::string names = variables.passphrase.empty() ? std::format("{} and {}", variables.key, variables.secret)
                                                                       : std::format("{}, {} and {}", variables.key, variables.secret, variables.passphrase);
                return std::unexpected(std::format("set {} to a {} API key of {}", names, to_string(environment), venue.name));
            }
            return VenueCredentials{.key = *key, .secret = *secret, .passphrase = *passphrase};
        }

        // What the venue's clients tell, printed.
        VenueEvents printed_events(const RobotVenue& venue, const Environment environment, std::function<void()> on_login_failed) {
            return {
                .on_logged_in = [] { std::println("private stream: logged in"); },
                .on_login_failed = [hint = std::format("is the key one of {}'s {}?", venue.name, to_string(environment)),
                                    on_login_failed = std::move(on_login_failed)](const std::string_view reason) {
                    std::println(stderr, "private stream: login refused: {} ({})", reason, hint);
                    on_login_failed();
                },
                .on_disconnected = [](const std::chrono::milliseconds retry_in) { std::println(stderr, "private stream: disconnected; again in {}", retry_in); },
                .on_request_failed = [](const live::OrderRequestFailure& failure) {
                    std::println(stderr, "  {} {}: {}{}", failure.client_order_id.value(), live::to_string(failure.request), failure.reason,
                                 failure.outcome_unknown ? " (outcome unknown)" : "");
                },
                .on_synced = [](const live::AccountSync& sync) {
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
            };
        }
    }

    int run_robot(const io::IOContext& context, const RobotVenue& venue, const RobotOptions& options) {
        if (!venue.venue->supports(options.environment)) {
            std::println(stderr, "error: {} has no {} environment", venue.name, to_string(options.environment));
            return 2;
        }
        if (options.environment == Environment::mainnet && !options.confirm_mainnet) {
            std::println(stderr, "error: mainnet trades real money; add --confirm-mainnet if that is meant");
            return 2;
        }
        auto credentials = credentials_of(venue, options.environment);
        if (!credentials) {
            std::println(stderr, "error: {}", credentials.error());
            return 2;
        }
        const std::string id = options.instrument.value_or(std::string(venue.default_instrument));
        const auto instrument = InstrumentId::from(id);
        const auto qty_decimal = protocol::parse_decimal(options.qty);
        if (!instrument || !qty_decimal || qty_decimal->raw() <= 0) {
            std::println(stderr, "error: {} is no instrument id, or {} no quantity", id, options.qty);
            return 2;
        }
        const Quantity<> qty(static_cast<FixedValue>(qty_decimal->raw()), qty_decimal->precision());

        // Held to the strategy's size: an order flips the position at most, and a few a minute.
        RiskConfig risk{
            .limits = {.max_order_quantity = Quantity<>(2 * qty.raw(), qty.precision()), .max_position_quantity = qty, .max_open_orders = 2},
            .submit_rate = RateLimit{.count = 10, .interval = 1min},
        };
        Node node(context, {.risk = std::move(risk)});

        // Stops the strategy, which closes its position, then lets its requests go out and ends.
        bool stopping = false;
        io::Timer grace;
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

        const VenueSettings settings{.environment = options.environment, .credentials = std::move(*credentials), .cancel_foreign_orders = options.cancel_foreign_orders};
        venue.venue->configure(settings, printed_events(venue, options.environment, shutdown));
        if (const auto attached = venue.venue->attach(node.node(), std::array{*instrument}); !attached) {
            std::println(stderr, "error: {}", attached.error());
            return 2;
        }
        node.add_strategy(std::make_unique<EmaCross>(node.context(), *instrument, qty, options.bars, options.fast, options.slow));

        auto signals = context.on_signals({SIGINT, SIGTERM}, [&](int) { shutdown(); });
        if (!signals) {
            std::println(stderr, "error: {}", signals.error().message());
            return 1;
        }
        io::Timer deadline;
        if (options.duration.count() > 0) {
            deadline = context.after(options.duration, shutdown);
        }

        std::println("scoof_robot on {} {}, {} (Ctrl+C to stop)", venue.name, to_string(options.environment), instrument->value());
        if (!node.start([] { std::println("ready: instruments loaded, logged in, account synced; strategy started"); })) {
            std::println(stderr, "error: the engines would not start");
            return 1;
        }
        io::Timer progress;
        std::function<void()> report_progress = [&] {
            if (node.running() || stopping) {
                return;
            }
            std::println("waiting: {} of {} clients ready", node.clients_ready(), node.clients_awaited());
            progress = context.after(PROGRESS_INTERVAL, report_progress);
        };
        progress = context.after(PROGRESS_INTERVAL, report_progress);

        context.run();

        if (const live::ExecutionClientStats* stats = venue.venue->stats()) {
            std::println("orders: {} sent, {} refused, {} with unknown outcome ({} look-ups), {} not sent; {} cancels", stats->submits, stats->refused,
                         stats->unknown, stats->look_ups, stats->invalid, stats->cancels);
        }
        if (const RiskEngine* checks = node.risk()) {
            std::println("risk: {} denied", checks->stats().denied);
        }
        return 0;
    }
}
