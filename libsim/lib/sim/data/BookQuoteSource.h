#pragma once

#include <optional>
#include <unordered_map>
#include <utility>
#include <variant>

#include "model/book/OrderBook.h"
#include "model/book/OrderBookDeltas.h"
#include "model/domain/InstrumentId.h"
#include "model/tick/QuoteTick.h"
#include "sim/data/BookQuoteStats.h"
#include "sim/data/DataSource.h"
#include "sim/data/ReaderSource.h"
#include "tools/TypePack.h"

namespace scoof::sim {
    // Order book updates as a reader reads them, and the quotes they make: after each update
    // that changes the top of its instrument's book, a QuoteTick of the new best bid and ask,
    // at the update's time. So a backtest of recorded books has quotes as a venue's ticker
    // would give them live: its strategies see both, and its simulated venues, which work
    // orders against quotes, fill at the bid and the ask the book had, the spread between them
    // paid.
    //
    // It keeps each instrument's book, built of the updates, to tell its top. An update a book
    // refuses, as out of turn, is given on as it was read, for the strategy to make of it what
    // a live one would; a book with nothing on a side, or crossed, makes no quote.
    //
    // A reader that can fail keeps why; reader() reaches it after the backtest, which ends for
    // this source where its reader stopped.
    //
    // Of the thread that runs the backtest, which reads it; `stats`, if given, are counted there.
    template<typename R, MarketData... Ts>
        requires ItemReader<R, Ts...> && one_of<QuoteTick, Ts...> && one_of<OrderBookDeltas, Ts...>
    class BookQuoteSource final: public DataSource<Ts...> {
    public:
        using Data = std::variant<Ts...>;

        explicit BookQuoteSource(R reader):
            _reader(std::move(reader)) {}

        // Counts in `stats` instead of its own, for one who reads them once the source is gone,
        // as a backtest's are with it; `stats` must outlive the source.
        BookQuoteSource(R reader, BookQuoteStats& stats):
            _reader(std::move(reader)),
            _stats(&stats) {}

        // It may point at its own counters.
        BookQuoteSource(const BookQuoteSource&) = delete;
        BookQuoteSource& operator=(const BookQuoteSource&) = delete;

        [[nodiscard]]
        std::optional<Data> next() override {
            if (_quote) {
                Data quote(std::move(*_quote));
                _quote.reset();
                return quote;
            }
            std::optional<OrderBookDeltas> update = _reader.next();
            if (!update) {
                return std::nullopt;
            }
            ++_stats->updates;
            quote_of(*update);
            return Data(std::move(*update));
        }

        [[nodiscard]]
        const R& reader() const noexcept {
            return _reader;
        }

        [[nodiscard]]
        const BookQuoteStats& stats() const noexcept {
            return *_stats;
        }

        // The book of `instrument` as the updates read so far left it; null if none was of it.
        [[nodiscard]]
        const OrderBook* book(const InstrumentId& instrument) const {
            const auto it = _books.find(instrument);
            return it == _books.end() ? nullptr : &it->second.book;
        }

    private:
        // An instrument's book, and the top of it the last quote told.
        struct Kept final {
            OrderBook book;
            std::optional<QuoteTick> told{};
        };

        // Applies `update` to its instrument's book, and keeps the quote of the new top, if it
        // changed, to give next.
        void quote_of(const OrderBookDeltas& update) {
            auto it = _books.find(update.instrument_id());
            if (it == _books.end()) {
                it = _books.emplace(update.instrument_id(), Kept{.book = OrderBook(update.instrument_id(), update.price_precision(), update.size_precision())}).first;
            }
            Kept& kept = it->second;
            if (!kept.book.apply(update)) {
                ++_stats->refused;
                return;
            }
            // Before the quote, which a crossed book has none of, so that it is counted. A bid at
            // the ask counts too, though a quote may have it: no venue's book stays so.
            if (kept.book.crossed()) {
                ++_stats->crossed;
                return;
            }
            const std::optional<QuoteTick> top = kept.book.to_quote(update.ts_local());
            if (!top) {
                return;
            }
            if (kept.told && same_top(*kept.told, *top)) {
                return;
            }
            kept.told = top;
            _quote = top;
            ++_stats->quotes;
        }

        [[nodiscard]]
        static bool same_top(const QuoteTick& a, const QuoteTick& b) noexcept {
            return a.bid() == b.bid() && a.ask() == b.ask() && a.bid_size() == b.bid_size() && a.ask_size() == b.ask_size();
        }

        R _reader;
        std::unordered_map<InstrumentId, Kept> _books;
        std::optional<QuoteTick> _quote; // of the update given last, to give next
        BookQuoteStats _own;
        BookQuoteStats* _stats = &_own;
    };
}
