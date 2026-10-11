#include "RobotRunner.h"

#include <chrono>
#include <csignal>
#include <cstdlib>
#include <format>
#include <functional>
#include <optional>
#include <print>
#include <string>
#include <utility>

#include "io/Timer.h"
#include "robot/Setup.h"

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

        // The API key the venue's variables hold; nothing unless each of them is set.
        std::optional<VenueCredentials> credentials_of(const VenueKeyVariables& variables) {
            const auto key = from_environment(variables.key);
            const auto secret = from_environment(variables.secret);
            const auto passphrase = variables.passphrase.empty() ? std::optional<std::string>("") : from_environment(variables.passphrase);
            if (!key || !secret || !passphrase) {
                return std::nullopt;
            }
            return VenueCredentials{.key = *key, .secret = *secret, .passphrase = *passphrase};
        }

        // The variables an API key is read from, named for the user.
        std::string names_of(const VenueKeyVariables& variables) {
            return variables.passphrase.empty() ? std::format("{} and {}", variables.key, variables.secret)
                                                : std::format("{}, {} and {}", variables.key, variables.secret, variables.passphrase);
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
        const VenueKeyVariables variables = venue.venue->key_variables();
        auto credentials = credentials_of(variables);
        if (!credentials) {
            std::println(stderr, "error: set {} to a {} API key of {}", names_of(variables), to_string(options.environment), venue.name);
            return 2;
        }
        const auto plan = plan_of(options.strategy, venue.default_instrument);
        if (!plan) {
            std::println(stderr, "error: {}", plan.error().detail);
            return 2;
        }
        LiveNode node(context, {.risk = risk_limits(*plan)});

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
        if (const auto ready = set_up(node.node(), *venue.venue, *plan); !ready) {
            std::println(stderr, "error: {}", ready.error().detail);
            return 2;
        }

        auto signals = context.on_signals({SIGINT, SIGTERM}, [&](int) { shutdown(); });
        if (!signals) {
            std::println(stderr, "error: {}", signals.error().message());
            return 1;
        }
        io::Timer deadline;
        if (options.duration.count() > 0) {
            deadline = context.after(options.duration, shutdown);
        }

        std::println("scoof_robot on {} {}, {} (Ctrl+C to stop)", venue.name, to_string(options.environment), plan->instrument.value());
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
