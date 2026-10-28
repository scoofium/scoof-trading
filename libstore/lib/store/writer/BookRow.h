#pragma once

#include <array>
#include <charconv>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <limits>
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
            _ts_event(book.ts_event()),
            _ts_init(book.ts_init()),
            _side(delta.side()),
            _snapshot(book.is_snapshot()) {
            // Twenty digits hold every std::uint64_t.
            _digits = static_cast<std::size_t>(std::to_chars(_sequence.data(), _sequence.data() + _sequence.size(), book.sequence()).ptr - _sequence.data());
        }

        [[nodiscard]]
        const InstrumentId& instrument() const noexcept {
            return _instrument;
        }

        [[nodiscard]]
        std::string_view kind() const noexcept {
            return _snapshot ? SNAPSHOT : UPDATE;
        }

        // The venue's number of the update, as its digits: BookReader takes them as text.
        [[nodiscard]]
        std::string_view sequence() const noexcept {
            return {_sequence.data(), _digits};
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
        std::chrono::milliseconds ts_event() const noexcept {
            return _ts_event;
        }

        [[nodiscard]]
        std::chrono::milliseconds ts_init() const noexcept {
            return _ts_init;
        }

    private:
        InstrumentId _instrument;
        Price<> _price;
        Quantity<> _size;
        std::chrono::milliseconds _ts_event;
        std::chrono::milliseconds _ts_init;
        std::array<char, std::numeric_limits<std::uint64_t>::digits10 + 1> _sequence{};
        std::size_t _digits = 0;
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
            Field{"ts_event", [](const store::BookRow& row) { return row.ts_event(); }},
            Field{"ts_init", [](const store::BookRow& row) { return row.ts_init(); }},
        };
    };
}
