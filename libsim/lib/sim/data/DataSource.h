#pragma once

#include <chrono>
#include <optional>
#include <variant>

#include "model/DataTraits.h"
#include "model/domain/Timestamp.h"

namespace scoof::sim {
    // When `data` happened at the venue: the time a backtest replays it at.
    template<MarketData... Ts>
    [[nodiscard]]
    VenueTime time_of(const std::variant<Ts...>& data) {
        return std::visit([](const auto& item) { return item.ts_venue(); }, data);
    }

    // Market data for a backtest, in the order it happened: by ts_venue, never decreasing. Of
    // the thread that runs the backtest, which reads it.
    template<MarketData... Ts>
    class DataSource {
    public:
        using Data = std::variant<Ts...>;

        virtual ~DataSource() = default;

        // The next item; nothing once there is none.
        [[nodiscard]]
        virtual std::optional<Data> next() = 0;
    };
}
