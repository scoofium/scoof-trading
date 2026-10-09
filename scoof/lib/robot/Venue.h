#pragma once

#include <chrono>
#include <expected>
#include <functional>
#include <string>
#include <string_view>
#include <utility>

#include "common/AccountSync.h"
#include "common/ExecutionClientCallbacks.h"
#include "common/ExecutionClientStats.h"
#include "common/OrderRequest.h"
#include "domain/InstrumentId.h"
#include "robot/Environment.h"
#include "robot/Robot.h"
#include "ws/WSCloseInfo.h"

namespace scoof::robot {
    // An API key, as read from the environment variables a venue names.
    struct VenueCredentials final {
        std::string key{};
        std::string secret{};
        std::string passphrase{}; // for a venue whose keys have one
    };

    // The environment variables a venue's API key is read from; `passphrase` is empty for a
    // venue whose keys have none.
    struct VenueKeyVariables final {
        std::string_view key;
        std::string_view secret;
        std::string_view passphrase{};
    };

    // How the robot trades on a venue.
    struct VenueSettings final {
        Environment environment = Environment::demo;
        VenueCredentials credentials{};
        // Cancel the open orders the robot did not place, when its client syncs the account.
        bool cancel_foreign_orders = false;
    };

    // What a venue's clients tell, whatever the venue, on the loop's thread. A venue whose
    // clients do not do something never tells it: one that does not sync the account, say.
    struct VenueEvents final {
        std::function<void()> on_logged_in{};
        std::function<void(std::string_view reason)> on_login_failed{};
        std::function<void(std::chrono::milliseconds retry_in)> on_disconnected{};
        std::function<void(const adapter::OrderRequestFailure& failure)> on_request_failed{};
        std::function<void(const adapter::AccountSync& sync)> on_synced{};
        std::function<void(std::string_view reason)> on_sync_failed{};
    };

    // An execution client's callbacks of a venue whose balances are `Balances`, telling `events`.
    template<typename Balances>
    [[nodiscard]]
    adapter::ExecutionClientCallbacks<Balances> client_callbacks(VenueEvents events) {
        return {
            .feed = {
                .on_logged_in = std::move(events.on_logged_in),
                .on_login_failed = std::move(events.on_login_failed),
                .on_disconnected = [on_disconnected = std::move(events.on_disconnected)](const ws::WSCloseInfo&, const std::chrono::milliseconds retry_in) {
                    if (on_disconnected) {
                        on_disconnected(retry_in);
                    }
                },
            },
            .on_request_failed = std::move(events.on_request_failed),
            .on_synced = std::move(events.on_synced),
            .on_sync_failed = std::move(events.on_sync_failed),
        };
    }

    // A venue the robot can trade on: what it takes to connect a Node to it. Everything else the
    // robot does, its strategy among it, knows nothing of the venue.
    //
    // A venue keeps what its clients use, such as its HTTPS clients, so it must outlive the
    // Node it attaches to; and its event loop must outlive it.
    class Venue {
    public:
        virtual ~Venue() = default;

        // Its name on the command line, e.g. "bybit".
        [[nodiscard]]
        virtual std::string_view name() const noexcept = 0;

        [[nodiscard]]
        virtual VenueKeyVariables key_variables() const noexcept = 0;

        // The instrument traded unless another is given: an engine instrument id of the venue.
        [[nodiscard]]
        virtual std::string_view default_instrument() const noexcept = 0;

        [[nodiscard]]
        virtual bool supports(Environment environment) const noexcept = 0;

        // Adds to `node` its market data client, loading what `instrument` is among, and its
        // execution client, as `settings` say, telling `events`. Once only; why not, if it
        // cannot: an instrument of another venue, or an environment it has not.
        [[nodiscard]]
        virtual std::expected<void, std::string> attach(Node& node, const InstrumentId& instrument, const VenueSettings& settings, VenueEvents events) = 0;

        // Its execution client's counters, once attached; null before.
        [[nodiscard]]
        virtual const adapter::ExecutionClientStats* stats() const noexcept = 0;
    };
}
