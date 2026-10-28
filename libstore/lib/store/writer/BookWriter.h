#pragma once

#include <cstdint>
#include <expected>
#include <filesystem>

#include "model/book/OrderBookDeltas.h"
#include "store/StoreError.h"
#include "store/writer/BookRow.h"
#include "store/writer/ParquetWriter.h"
#include "store/writer/ParquetWriterOptions.h"
#include "tools/decimal/FixedValue.h"

namespace scoof::store {
    // Writes the order book updates of one instrument to a Parquet file, a level a row, as
    // BookRow lays them out: what BookReader reads back by its default columns, given the same
    // precisions. Prices and sizes are DECIMAL columns at those precisions.
    //
    // An update is written as the levels it changes; a snapshot as every level, its rows of
    // kind "snapshot", and the book it replaces needs no rows of its own. An update that
    // changes no level writes nothing, as it changes nothing either.
    //
    // As for ParquetWriter, close() writes the footer, without which the file cannot be read.
    class BookWriter final {
    public:
        // Opens `path` to write the books of an instrument of these precisions; one already
        // there is replaced. The price and size scales are the precisions, unless `options`
        // gives them.
        [[nodiscard]]
        static std::expected<BookWriter, StoreError> create(const std::filesystem::path& path, FixedPrecision price_precision, FixedPrecision size_precision,
                                                            ParquetWriterOptions options = {});

        // Adds the rows of `book`. Fails, before any of it is written, for a book of other
        // precisions than the file's; for an update that clears the book, which has no level to
        // write a row of; and for a snapshot of an empty book, which has none either, and would
        // leave the book replayed as it was. Fails too as ParquetWriter::write() does, when the
        // file is to be given up.
        [[nodiscard]]
        std::expected<void, StoreError> write(const OrderBookDeltas& book);

        // Writes the rows kept and the footer, and closes the file.
        [[nodiscard]]
        std::expected<void, StoreError> close() {
            return _writer.close();
        }

        // Rows written so far, a level each.
        [[nodiscard]]
        std::uint64_t rows() const noexcept {
            return _writer.rows();
        }

        // Updates written so far, snapshots among them.
        [[nodiscard]]
        std::uint64_t updates() const noexcept {
            return _updates;
        }

    private:
        BookWriter(ParquetWriter<BookRow> writer, FixedPrecision price_precision, FixedPrecision size_precision) noexcept;

        ParquetWriter<BookRow> _writer;
        FixedPrecision _price_precision;
        FixedPrecision _size_precision;
        std::uint64_t _updates = 0;
    };
}
