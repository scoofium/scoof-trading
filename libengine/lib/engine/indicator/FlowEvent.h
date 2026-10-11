#pragma once

#include <chrono>
#include <cstdint>

#include "model/domain/Price.h"
#include "model/tick/AggressorSide.h"

namespace scoof::indicator {
    // What an order flow indicator is given, of one instrument, in the order it happened: a
    // trade, or a new top of the book. Prices stay exact, as a level is told by its price;
    // sizes are doubles, as they are summed and divided.
    //
    // Made by trade() and quote(), or of the model's ticks by input::flow().
    struct FlowEvent final {
        enum class Kind: std::uint8_t {
            Trade,
            Quote,
        };

        Kind kind = Kind::Trade;
        std::chrono::milliseconds ts{};
        // Of a trade: where, how much, and who took liquidity.
        Price<> price{0, 0};
        double size = 0.0;
        AggressorSide aggressor = AggressorSide::NoAggressor;
        // Of a quote: the best bid and ask, and what is displayed at each.
        Price<> bid{0, 0};
        Price<> ask{0, 0};
        double bid_size = 0.0;
        double ask_size = 0.0;

        [[nodiscard]]
        static constexpr FlowEvent trade(const Price<> price, const double size, const AggressorSide aggressor, const std::chrono::milliseconds ts) noexcept {
            FlowEvent event;
            event.kind = Kind::Trade;
            event.ts = ts;
            event.price = price;
            event.size = size;
            event.aggressor = aggressor;
            return event;
        }

        [[nodiscard]]
        static constexpr FlowEvent quote(const Price<> bid, const double bid_size, const Price<> ask, const double ask_size, const std::chrono::milliseconds ts) noexcept {
            FlowEvent event;
            event.kind = Kind::Quote;
            event.ts = ts;
            event.bid = bid;
            event.ask = ask;
            event.bid_size = bid_size;
            event.ask_size = ask_size;
            return event;
        }
    };
}
