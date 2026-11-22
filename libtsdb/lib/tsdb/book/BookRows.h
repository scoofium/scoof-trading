#pragma once

#include <cstddef>
#include <expected>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "connect/ilp/IlpBuffer.h"
#include "model/book/OrderBook.h"
#include "model/book/OrderBookDeltas.h"
#include "model/domain/InstrumentId.h"
#include "tsdb/error/TsdbError.h"

namespace scoof::tsdb {
    // Writes each instrument's order book after every update to it, as a line of its top
    // levels: a row a state of the book, which a database's queries read as they are (QuestDB's
    // bids[1][1], the best bid), rather than the updates, which they could not without
    // replaying them. Its table is book_table_schema()'s.
    //
    // A line is the instrument, as a symbol; `bids` and `asks`, each a DOUBLE[2][n] of its
    // prices then its sizes, best first, n up to the depth; the update's sequence; its ts_local;
    // and its ts_venue as the line's time. Prices and sizes are doubles, as an array's values
    // are, and so for reading, never to trade on.
    //
    // It keeps the books, applying each update: none is written of an instrument until its
    // first snapshot, as the book is not known before.
    //
    // Of one thread.
    class BookRows final {
    public:
        static constexpr std::string_view TABLE = "books";
        static constexpr std::size_t DEFAULT_DEPTH = 25;

        explicit BookRows(std::size_t depth = DEFAULT_DEPTH);

        // Applies `deltas` and writes the book after them: true if it did, false if there is no
        // book yet to write. Refuses an update the book does not take: a stale one, sent again or
        // late, with TsdbErrc::book_stale, leaving the book as it was to go on with the next; one
        // of other precisions than its snapshot's, with book_refused, forgetting the book until
        // a snapshot; and a line the buffer refuses.
        [[nodiscard]]
        std::expected<bool, TsdbError> write(ilp::IlpBuffer& buffer, std::string_view table, const OrderBookDeltas& deltas);

        [[nodiscard]]
        std::expected<bool, TsdbError> write(ilp::IlpBuffer& buffer, const OrderBookDeltas& deltas) {
            return write(buffer, TABLE, deltas);
        }

        // Forgets `instrument`'s book, so that nothing more is written of it until a snapshot,
        // as after the feed was lost.
        void forget(const InstrumentId& instrument) noexcept;

        // The book kept of `instrument`, if a snapshot of it came.
        [[nodiscard]]
        const OrderBook* book(const InstrumentId& instrument) const noexcept;

    private:
        // Writes a side as an array of its prices then its sizes.
        void write_side(ilp::IlpBuffer& buffer, std::string_view name, const OrderBook& book, BookSide side);

        std::size_t _depth;
        std::unordered_map<InstrumentId, OrderBook> _books;
        std::vector<double> _values; // a side's, kept between lines
    };
}
