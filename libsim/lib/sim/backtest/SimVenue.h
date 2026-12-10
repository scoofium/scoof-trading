#pragma once

#include <expected>
#include <format>
#include <span>
#include <string>
#include <string_view>
#include <utility>

#include "engine/node/Venue.h"
#include "engine/node/VenueError.h"
#include "model/DataTraits.h"
#include "model/domain/InstrumentId.h"
#include "sim/backtest/Backtest.h"
#include "sim/exchange/SimulatedExchange.h"

namespace scoof::sim {
    // A simulated venue, as a backtest's Node trades on it: a scoof::Venue, attached as a real
    // one is, so that what sets the node up is the same code live and in a backtest. Attached,
    // it is a SimulatedExchange of `backtest`, which gives it the data replayed to work its
    // orders against.
    //
    // It has no market data client of its own: the backtest's data is every venue's. The
    // instruments are the backtest's too, known from the start, so those it is asked to trade
    // must be among them.
    //
    // Of the backtest's thread. `backtest` must outlive it.
    template<MarketData... Ts>
    class SimVenue final: public Venue<Ts...> {
    public:
        using Node = scoof::Node<Ts...>;

        // `venue` is the venue of its instruments' ids, as "SIM" of "BTC-PERP.SIM".
        SimVenue(Backtest<Ts...>& backtest, const std::string_view venue, SimulatedExchangeConfig config = {}):
            _backtest(backtest),
            _venue(venue),
            _config(std::move(config)) {}

        // Why not, if it cannot: attached already, a node that is not its backtest's, an
        // instrument of another venue or not loaded, or a venue of that name there already.
        [[nodiscard]]
        std::expected<void, VenueError> attach(Node& node, const std::span<const InstrumentId> instruments) override {
            if (_exchange != nullptr) {
                return std::unexpected(VenueError{VenueErrc::already_attached, std::format("{} is attached already", _venue)});
            }
            if (&node != &_backtest.node()) {
                return std::unexpected(VenueError{VenueErrc::foreign_node, std::format("{} is simulated in another backtest than the node's", _venue)});
            }
            for (const InstrumentId& instrument: instruments) {
                if (instrument.venue() != _venue) {
                    return std::unexpected(VenueError{VenueErrc::unknown_instrument, std::format("{} is no instrument of {}", instrument.value(), _venue)});
                }
                if (node.instruments().find(instrument.value()) == nullptr) {
                    return std::unexpected(VenueError{VenueErrc::unknown_instrument, std::format("{} is not among the backtest's instruments", instrument.value())});
                }
            }
            _exchange = _backtest.add_venue(_venue, _config);
            if (_exchange == nullptr) {
                return std::unexpected(VenueError{VenueErrc::client_refused, std::format("the execution engine refused {}: is one there already?", _venue)});
            }
            return {};
        }

        // The exchange, with its account and counters, once attached; null before.
        [[nodiscard]]
        const SimulatedExchange* exchange() const noexcept {
            return _exchange;
        }

    private:
        Backtest<Ts...>& _backtest;
        std::string _venue;
        SimulatedExchangeConfig _config;
        SimulatedExchange* _exchange = nullptr; // the node's
    };
}
