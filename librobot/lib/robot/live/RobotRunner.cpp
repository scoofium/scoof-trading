#include "robot/live/RobotRunner.h"

#include <chrono>
#include <csignal>
#include <cstdlib>
#include <format>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "connect/io/Timer.h"
#include "robot/setup/Setup.h"

namespace scoof::robot {
    namespace {
        using namespace std::chrono_literals;

        // How long requests made on stopping have to go out.
        constexpr auto SHUTDOWN_GRACE = 3s;
        // How often it says what it waits for, until the strategy starts.
        constexpr auto PROGRESS_INTERVAL = 5s;

        [[nodiscard]]
        std::optional<std::string> from_environment(const std::string_view variable) {
            const char* value = std::getenv(std::string(variable).c_str());
            return value != nullptr && *value != '\0' ? std::optional(std::string(value)) : std::nullopt;
        }

        // The API key the venue's variables hold; nothing unless each of them is set.
        [[nodiscard]]
        std::optional<VenueCredentials> credentials_of(const VenueKeyVariables& variables) {
            const auto key = from_environment(variables.key);
            const auto secret = from_environment(variables.secret);
            const auto passphrase = variables.passphrase.empty() ? std::optional<std::string>("") : from_environment(variables.passphrase);
            if (!key || !secret || !passphrase) {
                return std::nullopt;
            }
            return VenueCredentials{.key = *key, .secret = *secret, .passphrase = *passphrase};
        }

        // The plan's instruments, named for the user.
        std::string traded(const TradingPlan& plan) {
            std::string out;
            for (const InstrumentId& instrument: plan.instruments) {
                out += out.empty() ? "" : ", ";
                out += instrument.value();
            }
            return out.empty() ? "no instrument" : out;
        }

        // The variables an API key is read from, named for the user.
        std::string names_of(const VenueKeyVariables& variables) {
            return variables.passphrase.empty() ? std::format("{} and {}", variables.key, variables.secret)
                                                : std::format("{}, {} and {}", variables.key, variables.secret, variables.passphrase);
        }

        // What the venue's clients tell, said to `reporter`, which must outlive them.
        VenueEvents reported_events(const RobotVenue& venue, const Environment environment, output::Reporter& reporter, std::function<void()> on_login_failed) {
            return {
                .on_logged_in = [&reporter] { reporter.info("private stream: logged in"); },
                .on_login_failed = [&reporter, hint = std::format("is the key one of {}'s {}?", venue.name, to_string(environment)),
                                    on_login_failed = std::move(on_login_failed)](const std::string_view reason) {
                    reporter.error("private stream: login refused: {} ({})", reason, hint);
                    on_login_failed();
                },
                .on_disconnected = [&reporter](const std::chrono::milliseconds retry_in) { reporter.error("private stream: disconnected; again in {}", retry_in); },
                .on_request_failed = [&reporter](const live::OrderRequestFailure& failure) {
                    reporter.error("  {} {}: {}{}", failure.client_order_id.value(), live::to_string(failure.request), failure.reason,
                                 failure.outcome_unknown ? " (outcome unknown)" : "");
                },
                .on_synced = [&reporter](const live::AccountSync& sync) {
                    reporter.info("account synced: {} positions, {} open orders, {} not placed by this run{}", sync.positions, sync.open_orders, sync.foreign_orders,
                                 sync.looked_up > 0 ? std::format(", {} closed meanwhile looked up", sync.looked_up) : "");
                    if (sync.foreign_canceled > 0) {
                        reporter.info("  canceling the {} orders not placed by this run", sync.foreign_canceled);
                    } else if (sync.foreign_orders > 0) {
                        reporter.error("  warning: {} open orders were not placed by this run; the strategy does not see them, but their fills move "
                                             "its position (--cancel-foreign-orders cancels them)",
                                     sync.foreign_orders);
                    }
                },
                .on_sync_failed = [&reporter](const std::string_view reason) { reporter.error("account sync failed, trying again: {}", reason); },
            };
        }
    }

    int run_robot(const io::IOContext& context, const RobotVenue& venue, const RobotOptions& options, output::Reporter& reporter, const StrategyRegistry& strategies,
                  const RobotAddonFactory& addon) {
        if (!venue.venue->supports(options.environment)) {
            reporter.error("error: {} has no {} environment", venue.name, to_string(options.environment));
            return 2;
        }
        if (options.environment == Environment::mainnet && !options.confirm_mainnet) {
            reporter.error("error: mainnet trades real money; add --confirm-mainnet if that is meant");
            return 2;
        }
        const VenueKeyVariables variables = venue.venue->key_variables();
        auto credentials = credentials_of(variables);
        if (!credentials) {
            reporter.error("error: set {} to a {} API key of {}", names_of(variables), to_string(options.environment), venue.name);
            return 2;
        }
        const auto plan = plan_of(options.strategy, venue.default_instrument, strategies);
        if (!plan) {
            reporter.error("error: {}", plan.error().detail);
            return 2;
        }
        LiveNode node(context, {.risk = plan->risk});

        // Stops the strategy, which closes its position, then lets its requests go out and ends.
        bool stopping = false;
        bool failed = false; // stopped as the venue refused the robot, not as it was asked to
        io::Timer grace;
        const auto shutdown = [&] {
            if (stopping) {
                return;
            }
            stopping = true;
            reporter.info("shutting down");
            if (!node.stop()) {
                reporter.info("  nothing had started yet");
            }
            grace = context.after(SHUTDOWN_GRACE, [&] { context.stop(); });
        };

        const VenueSettings settings{.environment = options.environment, .credentials = std::move(*credentials), .cancel_foreign_orders = options.cancel_foreign_orders,
                                     .reserves = options.reserves};
        venue.venue->configure(settings, reported_events(venue, options.environment, reporter, [&] {
            failed = true;
            shutdown();
        }));
        if (const auto ready = set_up(node.node(), *venue.venue, *plan, reporter); !ready) {
            reporter.error("error: {}", ready.error().detail);
            return 2;
        }
        // After the node, so destroyed before it: an addon listens to its engines.
        const RobotRun run{.plan = *plan, .venue = venue.name, .environment = to_string(options.environment), .started = node.node().clock().now().since_epoch()};
        std::unique_ptr<RobotAddon> added;
        if (addon) {
            added = addon(node.node(), run, reporter);
            if (!added) {
                return 1;
            }
        }

        auto signals = context.on_signals({SIGINT, SIGTERM}, [&](int) { shutdown(); });
        if (!signals) {
            reporter.error("error: {}", signals.error().message());
            return 1;
        }
        io::Timer deadline;
        if (options.duration.count() > 0) {
            deadline = context.after(options.duration, shutdown);
        }

        reporter.info("trading on {} {}: {} with {} (Ctrl+C to stop)", venue.name, to_string(options.environment), traded(*plan), plan->strategy->name);
        if (!node.start([&reporter] { reporter.info("ready: instruments loaded, logged in, account synced; strategy started"); })) {
            reporter.error("error: the engines would not start");
            return 1;
        }
        io::Timer progress;
        std::function<void()> report_progress = [&] {
            if (node.running() || stopping) {
                return;
            }
            reporter.info("waiting: {} of {} clients ready", node.clients_ready(), node.clients_awaited());
            progress = context.after(PROGRESS_INTERVAL, report_progress);
        };
        progress = context.after(PROGRESS_INTERVAL, report_progress);

        context.run();

        if (const live::ExecutionClientStats* stats = venue.venue->stats()) {
            reporter.info("orders: {} sent, {} refused, {} with unknown outcome ({} look-ups), {} not sent; {} cancels", stats->submits, stats->refused,
                         stats->unknown, stats->look_ups, stats->invalid, stats->cancels);
        }
        if (const RiskEngine* checks = node.risk()) {
            reporter.info("risk: {} denied", checks->stats().denied);
        }
        return failed ? 1 : 0;
    }
}
