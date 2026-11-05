#include "store/writer/RotatingBookWriter.h"

#include <utility>
#include <vector>

#include "model/book/BookLevel.h"
#include "model/book/BookSide.h"
#include "model/book/OrderBookDelta.h"

namespace scoof::store {
    std::expected<RotatingBookWriter, StoreError> RotatingBookWriter::create(RotationOptions rotation, const InstrumentSpec& instrument, ParquetWriterOptions options) {
        const auto price_precision = instrument.price_precision();
        const auto size_precision = instrument.size_precision();
        auto files = PeriodFiles<BookWriter>::create(std::move(rotation), [=, options = std::move(options)](const std::filesystem::path& path) {
            return BookWriter::create(path, price_precision, size_precision, options);
        });
        if (!files) {
            return std::unexpected(std::move(files.error()));
        }
        return RotatingBookWriter(std::move(*files), instrument);
    }

    RotatingBookWriter::RotatingBookWriter(PeriodFiles<BookWriter> files, const InstrumentSpec& instrument) noexcept:
        _files(std::move(files)),
        _book(instrument) {}

    std::expected<void, StoreError> RotatingBookWriter::write(const OrderBookDeltas& book) {
        auto file = _files.at(book.ts_local());
        if (!file) {
            return std::unexpected(std::move(file.error()));
        }
        const auto written = [&]() -> std::expected<void, StoreError> {
            if (file->opened && !book.is_snapshot()) {
                if (const auto start = snapshot(book.ts_local())) {
                    if (auto began = file->writer.write(*start); !began) {
                        return began;
                    }
                    ++_updates;
                }
            }
            return file->writer.write(book);
        }();
        // Kept whether or not it was written: the next file's snapshot is of the venue's book.
        keep(book);
        if (!written) {
            _files.abandon();
            return written;
        }
        ++_updates;
        return {};
    }

    std::optional<OrderBookDeltas> RotatingBookWriter::snapshot(const std::chrono::milliseconds ts_local) const {
        if (!_kept || _book.empty()) {
            return std::nullopt; // an empty snapshot is not written: BookWriter has no row for it
        }
        std::vector<OrderBookDelta> levels;
        levels.reserve(_book.levels(BookSide::Bid) + _book.levels(BookSide::Ask));
        for (const BookSide side: {BookSide::Bid, BookSide::Ask}) {
            _book.for_each_level(side, [&](const BookLevel& level) { levels.push_back(OrderBookDelta::add(side, level.price, level.size)); });
        }
        return OrderBookDeltas::from(_book.instrument_id(), _book.price_precision(), _book.size_precision(), std::move(levels), true, _book.sequence(), _book.ts_venue(), ts_local);
    }

    void RotatingBookWriter::keep(const OrderBookDeltas& book) {
        if (book.is_snapshot()) {
            // A venue may number a snapshot after a reconnect below the last update it sent.
            if (!_book.apply(book)) {
                _book.clear();
                _kept = _book.apply(book).has_value();
            } else {
                _kept = true;
            }
            return;
        }
        if (_kept && !_book.apply(book)) {
            _book.clear();
            _kept = false;
        }
    }
}
