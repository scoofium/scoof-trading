#pragma once

#include <chrono>
#include <expected>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>

#include "DataTraits.h"
#include "common/Environment.h"
#include "domain/InstrumentId.h"
#include "live/AccountSync.h"
#include "live/ExecutionClientCallbacks.h"
#include "live/ExecutionClientStats.h"
#include "live/OrderRequest.h"
#include "node/Node.h"
#include "node/Venue.h"
#include "node/VenueError.h"
#include "ws/WSCloseInfo.h"

namespace scoof::live {
    // Which of a venue's systems is traded on: mainnet, testnet or demo.
    using adapter::Environment;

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

    // How a venue is traded on.
    struct VenueSettings final {
        Environment environment = Environment::demo;
        VenueCredentials credentials{};
        // Cancel the open orders its client did not place, when it syncs the account.
        bool cancel_foreign_orders = false;
    };

    // What a venue's clients tell, whatever the venue, on the loop's thread. A venue whose
    // clients do not do something never tells it: one that does not sync the account, say.
    struct VenueEvents final {
        std::function<void()> on_logged_in{};
        std::function<void(std::string_view reason)> on_login_failed{};
        std::function<void(std::chrono::milliseconds retry_in)> on_disconnected{};
        std::function<void(const OrderRequestFailure& failure)> on_request_failed{};
        std::function<void(const AccountSync& sync)> on_synced{};
        std::function<void(std::string_view reason)> on_sync_failed{};
    };

    // An execution client's callbacks of a venue whose balances are `Balances`, telling `events`.
    template<typename Balances>
    [[nodiscard]]
    ExecutionClientCallbacks<Balances> client_callbacks(VenueEvents events) {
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

    // A real venue, as a Node of `Ts` trades on it live: a scoof::Venue, attached as any is, and
    // what only a real one has, the same whatever the venue: the environment traded on, the API
    // key, and what its clients tell. Say those with configure(), then attach() it.
    //
    // A venue keeps what its clients use, such as its HTTPS clients, so it must outlive the
    // node it attaches to; and its event loop must outlive it.
    template<MarketData... Ts>
    class Venue: public scoof::Venue<Ts...> {
    public:
        using Node = scoof::Node<Ts...>;

        [[nodiscard]]
        virtual VenueKeyVariables key_variables() const noexcept = 0;

        [[nodiscard]]
        virtual bool supports(Environment environment) const noexcept = 0;

        // How it is to be traded on, and what its clients are to tell: before attach().
        void configure(VenueSettings settings, VenueEvents events = {}) {
            _settings = std::move(settings);
            _events = std::move(events);
        }

        // Adds to `node` its market data client, loading the instrument lists `instruments` are
        // among, or those its feed loads by default if there are none, and its execution
        // client, as configured. Once only; why not, if it cannot: not configured, an
        // instrument of another venue, or an environment it has not.
        [[nodiscard]]
        std::expected<void, VenueError> attach(Node& node, const std::span<const InstrumentId> instruments) final {
            if (!_settings) {
                return std::unexpected(VenueError{VenueErrc::not_configured, "the venue is not configured: its environment and API key are not known"});
            }
            return attach_configured(node, instruments, *_settings, _events);
        }

        // Its execution client's counters, once attached; null before.
        [[nodiscard]]
        virtual const ExecutionClientStats* stats() const noexcept = 0;

    protected:
        // attach(), with what configure() was given.
        [[nodiscard]]
        virtual std::expected<void, VenueError> attach_configured(Node& node, std::span<const InstrumentId> instruments, const VenueSettings& settings,
                                                                   VenueEvents events) = 0;

    private:
        std::optional<VenueSettings> _settings;
        VenueEvents _events;
    };
}
