#pragma once

#include <chrono>
#include <expected>
#include <format>
#include <optional>
#include <span>
#include <string_view>
#include <utility>

#include "adapter/common/Environment.h"
#include "connect/ws/error/WSCloseInfo.h"
#include "engine/node/Node.h"
#include "engine/node/Venue.h"
#include "engine/node/VenueError.h"
#include "live/execution/ExecutionClientCallbacks.h"
#include "live/execution/ExecutionClientStats.h"
#include "live/venue/VenueEvents.h"
#include "live/venue/Reserve.h"
#include "live/venue/VenueKeyVariables.h"
#include "live/venue/VenueSettings.h"
#include "model/DataTraits.h"
#include "model/domain/InstrumentId.h"

namespace scoof::live {
    // Which of a venue's systems is traded on: mainnet, testnet or demo.
    using adapter::Environment;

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

        // The engine's name of it: its instruments' venue, and its clients', e.g. "BYBIT".
        [[nodiscard]]
        virtual std::string_view id() const noexcept = 0;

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
        // client, as configured, and sets the reserves on the node's execution engine. Once
        // only; why not, if it cannot: not configured, a reserve below zero, an instrument of
        // another venue, or an environment it has not.
        [[nodiscard]]
        std::expected<void, VenueError> attach(Node& node, std::span<const InstrumentId> instruments) final {
            if (!_settings) {
                return std::unexpected(VenueError{VenueErrc::not_configured, "the venue is not configured: its environment and API key are not known"});
            }
            for (const Reserve& reserve: _settings->reserves) {
                if (!node.execution().set_reserve(id(), reserve.currency, reserve.amount)) {
                    return std::unexpected(VenueError{VenueErrc::unsupported, std::format("a reserve of {} below zero", reserve.currency)});
                }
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
