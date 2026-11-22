#include "tsdb/book/BookRows.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>
#include <string>
#include <system_error>
#include <utility>

#include "connect/ilp/IlpTimestamp.h"
#include "model/book/BookError.h"
#include "tools/decimal/FixedDouble.h"

namespace scoof::tsdb {
    BookRows::BookRows(const std::size_t depth):
        _depth(depth) {
        _values.reserve(2 * depth);
    }

    void BookRows::forget(const InstrumentId& instrument) noexcept {
        static_cast<void>(_books.erase(instrument)); // none kept is nothing to forget
    }

    const OrderBook* BookRows::book(const InstrumentId& instrument) const noexcept {
        const auto found = _books.find(instrument);
        return found == _books.end() ? nullptr : &found->second;
    }

    void BookRows::write_side(ilp::IlpBuffer& buffer, const std::string_view name, const OrderBook& book, const BookSide side) {
        const auto count = std::min(book.levels(side), _depth);
        _values.resize(2 * count);
        std::size_t i = 0;
        book.for_each_level(side, [&](const BookLevel& level) {
            if (i == count) {
                return false;
            }
            _values[i] = to_double(level.price);
            _values[count + i] = to_double(level.size);
            ++i;
            return true;
        });
        const std::array<std::size_t, 2> shape{2, count};
        buffer.float64_array(name, shape, _values);
    }

    std::expected<bool, TsdbError> BookRows::write(ilp::IlpBuffer& buffer, const std::string_view table, const OrderBookDeltas& deltas) {
        auto found = _books.find(deltas.instrument_id());
        if (found == _books.end()) {
            if (!deltas.is_snapshot()) {
                return false;
            }
            found = _books.try_emplace(deltas.instrument_id(), deltas.instrument_id(), deltas.price_precision(), deltas.size_precision()).first;
        }
        auto& book = found->second;
        if (const auto applied = book.apply(deltas); !applied) {
            auto detail = std::string(to_string(applied.error()));
            if (applied.error() == BookError::Stale) {
                // Sent again, or late: the book is as it was, and goes on with the next.
                return std::unexpected(TsdbError{.errc = TsdbErrc::book_stale, .detail = std::move(detail)});
            }
            // Not the book it was: what is written of it waits for a snapshot.
            _books.erase(found);
            return std::unexpected(TsdbError{.errc = TsdbErrc::book_refused, .detail = std::move(detail)});
        }

        buffer.table(table).symbol("instrument", book.instrument_id().value());
        write_side(buffer, "bids", book, BookSide::Bid);
        write_side(buffer, "asks", book, BookSide::Ask);
        // A sequence past what a LONG holds is no venue's.
        buffer.int64("sequence", static_cast<std::int64_t>(std::min<std::uint64_t>(deltas.sequence(), std::numeric_limits<std::int64_t>::max())));
        buffer.timestamp("ts_local", ilp::IlpTimestamp{deltas.ts_local().since_epoch()});
        if (const auto written = buffer.at(ilp::IlpTimestamp{deltas.ts_venue().since_epoch()}); !written) {
            const std::error_code code = written.error().error;
            return std::unexpected(TsdbError{.errc = TsdbErrc::line_refused, .detail = code.message()});
        }
        return true;
    }
}
