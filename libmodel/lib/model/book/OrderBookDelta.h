#pragma once

#include "model/book/BookAction.h"
#include "model/book/BookSide.h"
#include "model/domain/Price.h"
#include "model/domain/Quantity.h"

namespace scoof {
    // One change to an order book of price levels (market by price): a level added, resized or
    // deleted, or the whole book cleared. Deltas come in OrderBookDeltas, which checks their
    // precisions against the book's.
    class OrderBookDelta final {
    public:
        // A level at `price` with `size`; one of zero size deletes the level instead, as venues
        // send it.
        [[nodiscard]]
        static constexpr OrderBookDelta add(const BookSide side, const Price<> price, const Quantity<> size) noexcept {
            return OrderBookDelta(BookAction::Add, side, price, size);
        }

        // The level at `price` now has `size`; zero deletes it, as for add().
        [[nodiscard]]
        static constexpr OrderBookDelta update(const BookSide side, const Price<> price, const Quantity<> size) noexcept {
            return OrderBookDelta(BookAction::Update, side, price, size);
        }

        // The level at `price` goes; its size is not looked at.
        [[nodiscard]]
        static constexpr OrderBookDelta remove(const BookSide side, const Price<> price) noexcept {
            return OrderBookDelta(BookAction::Delete, side, price, Quantity<>(0, price.precision()));
        }

        // Every level goes; its side, price and size are not looked at.
        [[nodiscard]]
        static constexpr OrderBookDelta clear() noexcept {
            return OrderBookDelta(BookAction::Clear, BookSide::Bid, Price<>(0, 0), Quantity<>(0, 0));
        }

        [[nodiscard]]
        constexpr BookAction action() const noexcept {
            return _action;
        }

        [[nodiscard]]
        constexpr BookSide side() const noexcept {
            return _side;
        }

        [[nodiscard]]
        constexpr Price<> price() const noexcept {
            return _price;
        }

        [[nodiscard]]
        constexpr Quantity<> size() const noexcept {
            return _size;
        }

        friend constexpr bool operator==(const OrderBookDelta&, const OrderBookDelta&) noexcept = default;

    private:
        constexpr OrderBookDelta(const BookAction action, const BookSide side, const Price<> price, const Quantity<> size) noexcept:
            _price(price),
            _size(size),
            _action(action),
            _side(side) {}

        Price<> _price;
        Quantity<> _size;
        BookAction _action;
        BookSide _side;
    };
}
