#pragma once

#include <optional>
#include <vector>

#include "adapter/bybit/protocol/msg/OrderBookLevel.h"
#include "adapter/bybit/protocol/msg/OrderBookUpdate.h"


namespace scoof::adapter::bybit::details {
    // The best bid and ask of a symbol, from the pushes of its depth-1 book ("orderbook.1."):
    // snapshots, which Bybit sends in practice, or deltas, which its documentation allows.
    class Level1Book final {
    public:
        // Applies a push of the book; whether the best bid or ask changed.
        [[nodiscard]]
        bool apply(const scoof::bybit::OrderBookUpdate& update) {
            const auto bid = _bid;
            const auto ask = _ask;
            if (update.type == scoof::bybit::UpdateType::Snapshot) {
                _bid = update.bids.empty() ? std::nullopt : std::optional(update.bids.front());
                _ask = update.asks.empty() ? std::nullopt : std::optional(update.asks.front());
            } else {
                apply_delta(update.bids, _bid);
                apply_delta(update.asks, _ask);
            }
            return !same(bid, _bid) || !same(ask, _ask);
        }

        // Forgets the book, as when the connection is new and its first push is a snapshot.
        void clear() noexcept {
            _bid.reset();
            _ask.reset();
        }

        [[nodiscard]]
        const std::optional<scoof::bybit::OrderBookLevel>& bid() const noexcept {
            return _bid;
        }

        [[nodiscard]]
        const std::optional<scoof::bybit::OrderBookLevel>& ask() const noexcept {
            return _ask;
        }

    private:
        // In a depth-1 book a level is the best one: a size of 0 removes it, any other replaces it.
        static void apply_delta(const std::vector<scoof::bybit::OrderBookLevel>& levels, std::optional<scoof::bybit::OrderBookLevel>& best) {
            for (const auto& level: levels) {
                if (level.size.raw() == 0) {
                    if (best && best->price == level.price) {
                        best.reset();
                    }
                } else {
                    best = level;
                }
            }
        }

        [[nodiscard]]
        static bool same(const std::optional<scoof::bybit::OrderBookLevel>& a, const std::optional<scoof::bybit::OrderBookLevel>& b) noexcept {
            if (!a || !b) {
                return a.has_value() == b.has_value();
            }
            return a->price == b->price && a->size == b->size;
        }

        std::optional<scoof::bybit::OrderBookLevel> _bid;
        std::optional<scoof::bybit::OrderBookLevel> _ask;
    };
}
