#include "store/writer/BookWriter.h"

#include <algorithm>
#include <format>
#include <utility>

#include "model/book/BookAction.h"
#include "model/book/OrderBookDelta.h"
#include "model/schema/Schema.h"
#include "store/StoreErrc.h"
#include "tools/str/CString.h"

namespace scoof::store {
    std::expected<BookWriter, StoreError> BookWriter::create(const std::filesystem::path& path, const FixedPrecision price_precision,
                                                             const FixedPrecision size_precision, ParquetWriterOptions options) {
        // A first row group of deletes alone would set the size column's scale by them.
        options.scales.try_emplace(CString<>(field_name<BookRow>("price")), price_precision);
        options.scales.try_emplace(CString<>(field_name<BookRow>("size")), size_precision);
        auto writer = ParquetWriter<BookRow>::create(path, std::move(options));
        if (!writer) {
            return std::unexpected(std::move(writer.error()));
        }
        return BookWriter(std::move(*writer), price_precision, size_precision);
    }

    BookWriter::BookWriter(ParquetWriter<BookRow> writer, const FixedPrecision price_precision, const FixedPrecision size_precision) noexcept:
        _writer(std::move(writer)),
        _price_precision(price_precision),
        _size_precision(size_precision) {}

    std::expected<void, StoreError> BookWriter::write(const OrderBookDeltas& book) {
        if (book.price_precision() != _price_precision || book.size_precision() != _size_precision) {
            return std::unexpected(StoreError{StoreErrc::invalid_value, std::format("a book of {} at precisions {} and {}, not the file's {} and {}", book.instrument_id().value(),
                                                                                    book.price_precision(), book.size_precision(), _price_precision, _size_precision)});
        }
        const auto clears = [](const OrderBookDelta& delta) { return delta.action() == BookAction::Clear; };
        if (!book.is_snapshot() && std::ranges::any_of(book.deltas(), clears)) {
            return std::unexpected(StoreError{StoreErrc::invalid_value, std::format("an update of {} clears the book, which no row says", book.instrument_id().value())});
        }
        // A snapshot is a clear already: what it holds is its levels.
        const auto levels = std::ranges::count_if(book.deltas(), [&](const OrderBookDelta& delta) { return !clears(delta); });
        if (levels == 0) {
            if (book.is_snapshot()) {
                return std::unexpected(StoreError{StoreErrc::invalid_value, std::format("a snapshot of {} has no levels, which no row says", book.instrument_id().value())});
            }
            return {};
        }
        for (const OrderBookDelta& delta: book.deltas()) {
            if (clears(delta)) {
                continue;
            }
            if (auto written = _writer.write(BookRow(book, delta)); !written) {
                return written;
            }
        }
        ++_updates;
        return {};
    }
}
