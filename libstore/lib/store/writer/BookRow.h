#pragma once

#include <array>
#include <chrono>
#include <cstdint>
#include <string_view>
#include <tuple>

#include "model/book/BookAction.h"
#include "model/book/BookSide.h"
#include "model/book/OrderBookDelta.h"
#include "model/book/OrderBookDeltas.h"
#include "model/domain/InstrumentId.h"
#include "model/domain/Price.h"
#include "model/domain/Quantity.h"
#include "model/schema/EnumField.h"
#include "model/schema/Field.h"
#include "model/schema/Schema.h"

namespace scoof::store {
    // One price level of an order book update, as BookWriter writes it, a row each: the layout
    // BookReader reads by its default columns. A row says the update it is of, by its kind and
    // the venue's number of it, and what the level now holds, a size of zero for one that went,
    // as venues record a depth stream; BookReader gives the rows of one update back together.
    class BookRow final {
    public:
        // What `kind` is for a snapshot's rows, which replace the book, and for an update's.
        static constexpr std::string_view SNAPSHOT = "snapshot";
        static constexpr std::string_view UPDATE = "update";

        // The level `delta` of `book` changes: a deleted level as of size zero, at the book's
        // size precision. Not of a Clear, which has no level.
        BookRow(const OrderBookDeltas& book, const OrderBookDelta& delta) noexcept:
            _instrument(book.instrument_id()),
            _price(delta.price()),
            _size(delta.action() == BookAction::Delete ? Quantity<>(0, book.size_precision()) : delta.size()),
            _ts_venue(book.ts_venue()),
            _ts_local(book.ts_local()),
            _sequence(book.sequence()),
            _side(delta.side()),
            _snapshot(book.is_snapshot()) {}

        [[nodiscard]]
        const InstrumentId& instrument() const noexcept {
            return _instrument;
        }

        [[nodiscard]]
        std::string_view kind() const noexcept {
            return _snapshot ? SNAPSHOT : UPDATE;
        }

        // The venue's number of the update: a column of integers, which BookReader takes as
        // their digits, and which increase by little from row to row, so cost little.
        [[nodiscard]]
        std::uint64_t sequence() const noexcept {
            return _sequence;
        }

        [[nodiscard]]
        BookSide side() const noexcept {
            return _side;
        }

        [[nodiscard]]
        Price<> price() const noexcept {
            return _price;
        }

        [[nodiscard]]
        Quantity<> size() const noexcept {
            return _size;
        }

        [[nodiscard]]
        std::chrono::milliseconds ts_venue() const noexcept {
            return _ts_venue;
        }

        [[nodiscard]]
        std::chrono::milliseconds ts_local() const noexcept {
            return _ts_local;
        }

    private:
        InstrumentId _instrument;
        Price<> _price;
        Quantity<> _size;
        std::chrono::milliseconds _ts_venue;
        std::chrono::milliseconds _ts_local;
        std::uint64_t _sequence;
        BookSide _side;
        bool _snapshot;
    };
}

namespace scoof {
    // Only written: BookReader reads the rows back as the updates they are of.
    template<>
    struct Schema<store::BookRow> {
        static constexpr std::string_view name = "book_level";

        static constexpr std::tuple fields{
            Field{"instrument", [](const store::BookRow& row) { return row.instrument(); }},
            Field{"kind", [](const store::BookRow& row) { return row.kind(); }},
            Field{"sequence", [](const store::BookRow& row) { return row.sequence(); }},
            EnumField{"side", [](const store::BookRow& row) { return row.side(); }, std::array{BookSide::Bid, BookSide::Ask}},
            Field{"price", [](const store::BookRow& row) { return row.price(); }},
            Field{"size", [](const store::BookRow& row) { return row.size(); }},
            Field{"ts_venue", [](const store::BookRow& row) { return row.ts_venue(); }},
            Field{"ts_local", [](const store::BookRow& row) { return row.ts_local(); }},
        };
    };
}
