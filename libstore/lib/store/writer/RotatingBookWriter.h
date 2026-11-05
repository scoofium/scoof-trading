#pragma once

#include <cstdint>
#include <expected>
#include <optional>

#include "model/book/OrderBook.h"
#include "model/book/OrderBookDeltas.h"
#include "model/domain/Timestamp.h"
#include "model/instrument/InstrumentSpec.h"
#include "store/StoreError.h"
#include "store/writer/BookWriter.h"
#include "store/writer/ParquetWriterOptions.h"
#include "store/writer/PeriodFiles.h"
#include "store/writer/RotationOptions.h"

namespace scoof::store {
    // Writes the order book updates of one instrument as BookWriter does, to a file each period
    // of their ts_local, as RotatingWriter does items of other types. A file of updates alone
    // could not be replayed without the one before, so the writer keeps the book, and a file
    // begins with a snapshot of it, as of the update before, unless its first update is one.
    //
    // The book is kept from the first snapshot on: a file opened before one, or after an update
    // the book refused as out of order, until the next snapshot, begins with what it is given.
    class RotatingBookWriter final {
    public:
        // Fails for a period PeriodFiles does not take. No file is opened before the first update.
        [[nodiscard]]
        static std::expected<RotatingBookWriter, StoreError> create(RotationOptions rotation, const InstrumentSpec& instrument, ParquetWriterOptions options = {});

        // Adds the rows of `book` to the file of its period, opening it, the one before closed,
        // and its snapshot first, if it is a new period. Fails as BookWriter::write() does; any
        // failure gives the file up, kept as its .part: the next update starts another file of
        // the period, from a snapshot of the book.
        [[nodiscard]]
        std::expected<void, StoreError> write(const OrderBookDeltas& book);

        // Closes the file being written and gives it its name; see RotatingWriter::close().
        [[nodiscard]]
        std::expected<void, StoreError> close() {
            return _files.close();
        }

        // Closes the file being written if its period ended at `now`; see PeriodFiles::close_ended().
        // The book is still kept, for the next file's snapshot.
        [[nodiscard]]
        std::expected<void, StoreError> close_ended(const std::chrono::milliseconds now) {
            return _files.close_ended(now);
        }

        // Updates written so far, to every file, snapshots that began them among them.
        [[nodiscard]]
        std::uint64_t updates() const noexcept {
            return _updates;
        }

        [[nodiscard]]
        const PeriodFiles<BookWriter>& files() const noexcept {
            return _files;
        }

    private:
        RotatingBookWriter(PeriodFiles<BookWriter> files, const InstrumentSpec& instrument) noexcept;

        // The book as a snapshot, stamped received at `ts_local`; none while it is not kept.
        [[nodiscard]]
        std::optional<OrderBookDeltas> snapshot(LocalTime ts_local) const;

        // Applies `book` to the one kept; a snapshot the book refuses replaces it all the same.
        void keep(const OrderBookDeltas& book);

        PeriodFiles<BookWriter> _files;
        OrderBook _book;
        bool _kept = false; // whether `_book` is the venue's, from a snapshot on
        std::uint64_t _updates = 0;
    };
}
