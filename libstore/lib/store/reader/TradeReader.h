#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <memory>
#include <optional>

#include "model/tick/TradeTick.h"
#include "store/StoreError.h"
#include "store/columns/TradeColumns.h"

namespace scoof::store {
    namespace details {
        class ParquetRows;
    }

    // Reads the trades of a Parquet file, a row at a time, as `columns` describes them, in the
    // order of the file's rows, which must be of ts_venue, never decreasing: the order a
    // backtest replays them in. A row of no size is no trade, and is left out.
    class TradeReader final {
    public:
        [[nodiscard]]
        static std::expected<TradeReader, StoreError> open(const std::filesystem::path& path, const TradeColumns& columns);

        TradeReader(TradeReader&&) noexcept;
        TradeReader& operator=(TradeReader&&) noexcept;
        ~TradeReader();

        // The next trade; nothing once there is none, or once a row could not be read, when
        // error() says why. A reader that has failed stays so.
        [[nodiscard]]
        std::optional<TradeTick> next();

        [[nodiscard]]
        const std::optional<StoreError>& error() const noexcept {
            return _error;
        }

        // Trades read so far.
        [[nodiscard]]
        std::uint64_t count() const noexcept {
            return _count;
        }

        // Rows left out so far, as of no size.
        [[nodiscard]]
        std::uint64_t skipped() const noexcept {
            return _skipped;
        }

    private:
        // Where each field's column is among those read.
        struct Positions final {
            std::size_t ts_venue = 0;
            std::size_t ts_local = 0;
            std::size_t instrument = 0;
            std::size_t price = 0;
            std::size_t size = 0;
            std::size_t aggressor = 0;
            std::size_t buyer_maker = 0;
            std::size_t trade_id = 0;
        };

        TradeReader(std::unique_ptr<details::ParquetRows> rows, const TradeColumns& columns, Positions at);

        std::unique_ptr<details::ParquetRows> _rows;
        Positions _at;
        TradeColumns _columns;
        std::optional<StoreError> _error;
        std::chrono::milliseconds _last_event{std::chrono::milliseconds::min()};
        std::uint64_t _count = 0;
        std::uint64_t _skipped = 0;
    };
}
