#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <memory>
#include <optional>

#include "model/book/OrderBookDelta.h"
#include "model/book/OrderBookDeltas.h"
#include "model/domain/InstrumentId.h"
#include "model/domain/Timestamp.h"
#include "store/StoreError.h"
#include "store/columns/BookColumns.h"

namespace scoof::store {
    namespace details {
        class ParquetRows;
    }

    // Reads the order book updates of a Parquet file, an update at a time, as `columns`
    // describes them: the rows of one update, a level each, come back together as its
    // OrderBookDeltas, in the order of the file's rows, which must be of ts_venue, never
    // decreasing: the order a backtest replays them in.
    class BookReader final {
    public:
        [[nodiscard]]
        static std::expected<BookReader, StoreError> open(const std::filesystem::path& path, const BookColumns& columns);

        BookReader(BookReader&&) noexcept;
        BookReader& operator=(BookReader&&) noexcept;
        ~BookReader();

        // The next update, whole; nothing once there is none, or once a row could not be read,
        // when error() says why and the update it was of is not given. A reader that has
        // failed stays so.
        [[nodiscard]]
        std::optional<OrderBookDeltas> next();

        [[nodiscard]]
        const std::optional<StoreError>& error() const noexcept {
            return _error;
        }

        // Updates read so far.
        [[nodiscard]]
        std::uint64_t count() const noexcept {
            return _count;
        }

    private:
        // Where each field's column is among those read.
        struct Positions final {
            std::size_t ts_venue = 0;
            std::size_t ts_local = 0;
            std::size_t instrument = 0;
            std::size_t side = 0;
            std::size_t price = 0;
            std::size_t size = 0;
            std::size_t kind = 0;
            std::size_t sequence = 0;
        };

        // A row: the level it changes, and the update it is of.
        struct Row final {
            InstrumentId instrument;
            VenueTime ts_venue{};
            LocalTime ts_local{};
            bool snapshot = false;
            std::uint64_t sequence = 0;
            OrderBookDelta delta;

            // Whether `other` is of the same update.
            [[nodiscard]]
            bool with(const Row& other, bool by_sequence) const noexcept;
        };

        BookReader(std::unique_ptr<details::ParquetRows> rows, const BookColumns& columns, Positions at);

        // The next row; nothing at the end of the file.
        [[nodiscard]]
        std::expected<std::optional<Row>, StoreError> read_row();

        std::unique_ptr<details::ParquetRows> _rows;
        Positions _at;
        BookColumns _columns;
        std::optional<Row> _pending; // the first row of the next update, read to find the end of the last
        std::optional<StoreError> _error;
        std::chrono::milliseconds _last_event{std::chrono::milliseconds::min()};
        std::uint64_t _count = 0;
    };
}
