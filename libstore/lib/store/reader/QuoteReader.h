#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <memory>
#include <optional>

#include "model/tick/QuoteTick.h"
#include "store/StoreError.h"
#include "store/columns/QuoteColumns.h"

namespace scoof::store {
    namespace details {
        class ParquetRows;
    }

    // Reads the best bid and ask quotes of a Parquet file, a row at a time, as `columns`
    // describes them, in the order of the file's rows, which must be of ts_venue, never
    // decreasing: the order a backtest replays them in.
    class QuoteReader final {
    public:
        [[nodiscard]]
        static std::expected<QuoteReader, StoreError> open(const std::filesystem::path& path, const QuoteColumns& columns);

        QuoteReader(QuoteReader&&) noexcept;
        QuoteReader& operator=(QuoteReader&&) noexcept;
        ~QuoteReader();

        // The next quote; nothing once there is none, or once a row could not be read, when
        // error() says why. A reader that has failed stays so.
        [[nodiscard]]
        std::optional<QuoteTick> next();

        [[nodiscard]]
        const std::optional<StoreError>& error() const noexcept {
            return _error;
        }

        // Quotes read so far.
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
            std::size_t bid_price = 0;
            std::size_t ask_price = 0;
            std::size_t bid_size = 0;
            std::size_t ask_size = 0;
        };

        QuoteReader(std::unique_ptr<details::ParquetRows> rows, const QuoteColumns& columns, Positions at);

        std::unique_ptr<details::ParquetRows> _rows;
        Positions _at;
        QuoteColumns _columns;
        std::optional<StoreError> _error;
        std::chrono::milliseconds _last_event{std::chrono::milliseconds::min()};
        std::uint64_t _count = 0;
    };
}
