#pragma once

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <ranges>
#include <type_traits>
#include <vector>

#include "model/book/BookAction.h"
#include "model/book/BookError.h"
#include "model/book/BookLevel.h"
#include "model/book/BookSide.h"
#include "model/book/OrderBookDeltas.h"
#include "model/domain/InstrumentId.h"
#include "model/domain/Price.h"
#include "model/domain/Quantity.h"
#include "model/domain/Timestamp.h"
#include "model/instrument/InstrumentSpec.h"
#include "model/tick/QuoteTick.h"
#include "tools/decimal/DynamicPrecision.h"
#include "tools/decimal/FixedValue.h"
#include "tools/decimal/details/MathUtils.h"

namespace scoof {
    // An instrument's order book by price level (market by price), kept up to date by applying
    // OrderBookDeltas: the size resting at each price on each side, best first. Not thread-safe.
    //
    // Each side is a vector sorted with its best level last, so that the changes venues send
    // most, near the top of the book, move the fewest levels.
    class OrderBook final {
    public:
        OrderBook(const InstrumentId& instrument_id, const FixedPrecision price_precision, const FixedPrecision size_precision) noexcept:
            _instrument_id(instrument_id),
            _price_precision(price_precision),
            _size_precision(size_precision) {}

        explicit OrderBook(const InstrumentSpec& spec) noexcept:
            OrderBook(spec.id(), spec.price_precision(), spec.size_precision()) {}

        // Applies `deltas` whole, after clearing the book for a snapshot, or not at all.
        std::expected<void, BookError> apply(const OrderBookDeltas& deltas);

        // Empties the book and forgets its sequence, so that any update applies next, as after
        // a reconnect.
        void clear() noexcept {
            clear_levels();
            _sequence = 0;
        }

        [[nodiscard]]
        const InstrumentId& instrument_id() const noexcept {
            return _instrument_id;
        }

        [[nodiscard]]
        FixedPrecision price_precision() const noexcept {
            return _price_precision;
        }

        [[nodiscard]]
        FixedPrecision size_precision() const noexcept {
            return _size_precision;
        }

        // The sequence of the last update applied; 0 if none had one.
        [[nodiscard]]
        std::uint64_t sequence() const noexcept {
            return _sequence;
        }

        // When the last update applied happened at the venue; 0 before any.
        [[nodiscard]]
        VenueTime ts_venue() const noexcept {
            return _ts_venue;
        }

        // Updates applied so far.
        [[nodiscard]]
        std::uint64_t update_count() const noexcept {
            return _updates;
        }

        [[nodiscard]]
        bool empty() const noexcept {
            return _bids.empty() && _asks.empty();
        }

        // The number of price levels on `side`.
        [[nodiscard]]
        std::size_t levels(const BookSide side) const noexcept {
            return side_of(side).size();
        }

        // The level `depth` places from the best on `side`: 0 is the best. Nothing past the last.
        [[nodiscard]]
        std::optional<BookLevel> level(const BookSide side, const std::size_t depth) const noexcept {
            const auto& levels = side_of(side);
            if (depth >= levels.size()) {
                return std::nullopt;
            }
            return to_level(levels[levels.size() - 1 - depth]);
        }

        [[nodiscard]]
        std::optional<BookLevel> best_bid() const noexcept {
            return level(BookSide::Bid, 0);
        }

        [[nodiscard]]
        std::optional<BookLevel> best_ask() const noexcept {
            return level(BookSide::Ask, 0);
        }

        // The best `count` levels of `side`, best first.
        [[nodiscard]]
        std::vector<BookLevel> depth(const BookSide side, const std::size_t count) const;

        // Calls `visit(BookLevel)` with each level of `side`, best first, until it returns false
        // if it returns a bool; without allocating.
        template<typename Visit>
        void for_each_level(const BookSide side, Visit&& visit) const {
            const auto& levels = side_of(side);
            for (auto it = levels.rbegin(); it != levels.rend(); ++it) {
                if constexpr (std::is_same_v<decltype(visit(to_level(*it))), bool>) {
                    if (!visit(to_level(*it))) {
                        return;
                    }
                } else {
                    visit(to_level(*it));
                }
            }
        }

        // The size resting at `price` on `side`; zero if there is no such level, or `price` is
        // not at the book's precision.
        [[nodiscard]]
        Quantity<> size_at(const BookSide side, const Price<> price) const noexcept;

        // The best ask less the best bid; below zero when the book is crossed. Nothing unless
        // both sides have a level, or when it is out of range.
        [[nodiscard]]
        std::optional<Price<>> spread() const noexcept;

        // Halfway between the best bid and ask, exactly: at one more digit than the book's
        // prices. Nothing unless both sides have a level, or when it is out of range.
        [[nodiscard]]
        std::optional<Price<>> midpoint() const noexcept;

        // Whether the best bid reaches the best ask, which a venue's book never does for long:
        // a sign of a missed update.
        [[nodiscard]]
        bool crossed() const noexcept {
            return !_bids.empty() && !_asks.empty() && _bids.back().price >= _asks.back().price;
        }

        // The top of the book as a quote, timed as the last update. Nothing unless both sides
        // have a level, or when the book is crossed, as no quote is.
        [[nodiscard]]
        std::optional<QuoteTick> to_quote(const LocalTime ts_local) const noexcept;

    private:
        struct Level final {
            SignedFixedValue price;
            FixedValue size;
        };
        using Levels = std::vector<Level>;

        [[nodiscard]]
        const Levels& side_of(const BookSide side) const noexcept {
            return side == BookSide::Bid ? _bids : _asks;
        }

        [[nodiscard]]
        Levels& side_of(const BookSide side) noexcept {
            return side == BookSide::Bid ? _bids : _asks;
        }

        [[nodiscard]]
        BookLevel to_level(const Level& level) const noexcept {
            return BookLevel{.price = Price<>(level.price, _price_precision), .size = Quantity<>(level.size, _size_precision)};
        }

        // Where `price` is, or would go, among `levels`: bids rise to the best, asks fall to it.
        template<typename L>
        static std::ranges::iterator_t<L> find(L& levels, const BookSide side, const SignedFixedValue price) noexcept {
            return side == BookSide::Bid ? std::ranges::lower_bound(levels, price, std::ranges::less{}, &Level::price)
                                         : std::ranges::lower_bound(levels, price, std::ranges::greater{}, &Level::price);
        }

        // The level at `price` gets `size`; zero deletes it.
        void set(const BookSide side, const SignedFixedValue price, const FixedValue size);

        void clear_levels() noexcept {
            _bids.clear();
            _asks.clear();
        }

        InstrumentId _instrument_id;
        FixedPrecision _price_precision;
        FixedPrecision _size_precision;
        Levels _bids; // rising: the best, highest, last
        Levels _asks; // falling: the best, lowest, last
        std::uint64_t _sequence = 0;
        VenueTime _ts_venue{};
        std::uint64_t _updates = 0;
    };
}
