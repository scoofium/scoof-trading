#pragma once

#include <expected>
#include <span>

#include "engine/node/Node.h"
#include "engine/node/VenueError.h"
#include "model/DataTraits.h"
#include "model/domain/InstrumentId.h"

namespace scoof {
    // A venue a Node of `Ts` can trade on: what it takes to connect the node to it, the same
    // whatever the venue, real (live::Venue) or simulated (sim::SimVenue), so that what sets a
    // node up knows nothing of the venue, nor whether it runs live or in a backtest.
    //
    // A venue may keep what its clients use, so it must outlive the node it attaches to.
    template<MarketData... Ts>
    class Venue {
    public:
        using Node = scoof::Node<Ts...>;

        virtual ~Venue() = default;

        // Adds its clients to `node`, to trade `instruments`: its market data client, if it has
        // one of its own, and its execution client. Once only; why not, if it cannot: an
        // instrument of another venue, say.
        [[nodiscard]]
        virtual std::expected<void, VenueError> attach(Node& node, std::span<const InstrumentId> instruments) = 0;
    };
}
